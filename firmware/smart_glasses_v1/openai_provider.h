#ifndef OPENAI_PROVIDER_H
#define OPENAI_PROVIDER_H

#include "ai_provider.h"
#include "json_helpers.h"

// =====================================================================
//  PROVIDER OPENAI: Whisper (STT) -> GPT Vision -> TTS (PCM 24kHz)
//  Dimostra l'indipendenza dal servizio: basta impostare AI_PROVIDER=openai
// =====================================================================

class OpenAIProvider : public IAIProvider {
public:
    const char* getName() const override {
        return "OpenAI";
    }

    AIResult processMultimodal(
        const uint8_t* jpegData, size_t jpegLen,
        const uint8_t* wavData,  size_t wavLen,
        const AppConfig& config
    ) override {
        AIResult result;

        if (!hasValidApiKey(config)) {
            result.errorMessage = "API Key OpenAI non configurata in settings.txt!";
            return result;
        }

        String userPrompt, errMsg;
        if (!transcribeAudio(wavData, wavLen, config, userPrompt, errMsg)) {
            result.errorMessage = errMsg;
            return result;
        }
        Serial.printf("[OPENAI] Trascrizione: \"%s\"\n", userPrompt.c_str());

        String answerText;
        if (!analyzeVision(jpegData, jpegLen, userPrompt, config, answerText, errMsg)) {
            result.errorMessage = errMsg;
            return result;
        }
        result.textResponse = answerText;
        result.success = true;
        Serial.printf("[OPENAI] Risposta testo: \"%s\"\n", answerText.c_str());

        if (!synthesizeSpeech(answerText, config, result, errMsg)) {
            Serial.printf("[OPENAI TTS] Avviso: %s\n", errMsg.c_str());
        }
        return result;
    }

private:
    bool postOpenAI(const char* path, const String& apiKey, const char* body, size_t bodyLen,
                    const char* contentType, const char* tag,
                    char** outRespBuf, size_t& outRespLen, String& outError) {
        String authHeader = "Authorization: Bearer " + apiKey;
        int code = 0;
        bool posted = postHttpsChunked("api.openai.com", path, body, bodyLen,
                                       code, outRespBuf, outRespLen,
                                       authHeader.c_str(), contentType);
        if (!posted || !*outRespBuf || code != 200) {
            if (*outRespBuf) { free(*outRespBuf); *outRespBuf = nullptr; }
            outError = String(tag) + " HTTP " + String(code);
            return false;
        }
        return true;
    }

    bool transcribeAudio(const uint8_t* wavData, size_t wavLen, const AppConfig& config,
                         String& outText, String& outError) {
        const String boundary = "----SmartGlassesBoundary7MA4YWxk";
        String partStart = "--" + boundary + "\r\n"
            "Content-Disposition: form-data; name=\"model\"\r\n\r\nwhisper-1\r\n"
            "--" + boundary + "\r\n"
            "Content-Disposition: form-data; name=\"language\"\r\n\r\n" + config.ai_language + "\r\n"
            "--" + boundary + "\r\n"
            "Content-Disposition: form-data; name=\"file\"; filename=\"prompt.wav\"\r\n"
            "Content-Type: audio/wav\r\n\r\n";
        String partEnd = "\r\n--" + boundary + "--\r\n";

        PsramBufferStream body;
        if (!body.begin(partStart.length() + wavLen + partEnd.length() + 16)) {
            outError = "PSRAM insufficiente per multipart Whisper";
            return false;
        }
        body.print(partStart);
        body.write(wavData, wavLen);
        body.print(partEnd);

        String cType = "multipart/form-data; boundary=" + boundary;
        char* respBuf = nullptr;
        size_t respLen = 0;
        bool ok = postOpenAI("/v1/audio/transcriptions", config.ai_api_key,
                             body.data, body.length, cType.c_str(), "Whisper",
                             &respBuf, respLen, outError);
        body.release();
        if (!ok) return false;

        outText = extractJsonStringValue(respBuf, "text");
        free(respBuf);
        if (outText.length() == 0) {
            outError = "Trascrizione vocale vuota";
            return false;
        }
        return true;
    }

    bool analyzeVision(const uint8_t* jpegData, size_t jpegLen, const String& userPrompt,
                       const AppConfig& config, String& outText, String& outError) {
        size_t b64Len = 0;
        char* b64Img = base64EncodePSRAM(jpegData, jpegLen, &b64Len);
        if (!b64Img) {
            outError = "PSRAM insufficiente per immagine Base64";
            return false;
        }

        String model = config.ai_model.startsWith("gpt") ? config.ai_model : "gpt-4o-mini";
        PsramBufferStream jsonBody;
        if (!jsonBody.begin(b64Len + 2048)) {
            free(b64Img);
            outError = "PSRAM insufficiente per JSON Vision";
            return false;
        }

        jsonBody.print("{\"model\":\"");
        jsonBody.print(jsonEscape(model));
        jsonBody.print("\",\"max_tokens\":200,\"messages\":[");
        jsonBody.print("{\"role\":\"system\",\"content\":\"");
        jsonBody.print(jsonEscape(config.system_prompt));
        jsonBody.print("\"},{\"role\":\"user\",\"content\":[");
        jsonBody.print("{\"type\":\"text\",\"text\":\"");
        jsonBody.print(jsonEscape(userPrompt));
        jsonBody.print("\"},{\"type\":\"image_url\",\"image_url\":{\"url\":\"data:image/jpeg;base64,");
        jsonBody.write((const uint8_t*)b64Img, b64Len);
        jsonBody.print("\"}}]}]}");
        free(b64Img);

        char* respBuf = nullptr;
        size_t respLen = 0;
        bool ok = postOpenAI("/v1/chat/completions", config.ai_api_key,
                             jsonBody.data, jsonBody.length, "application/json", "OpenAI Vision",
                             &respBuf, respLen, outError);
        jsonBody.release();
        if (!ok) return false;

        outText = extractJsonStringValue(respBuf, "content");
        free(respBuf);
        if (outText.length() == 0) {
            outError = "Risposta vuota da OpenAI Vision";
            return false;
        }
        return true;
    }

    bool synthesizeSpeech(const String& text, const AppConfig& config,
                          AIResult& result, String& outError) {
        String payload = "{\"model\":\"tts-1\",\"voice\":\"alloy\",\"response_format\":\"pcm\",\"input\":\"" +
                         jsonEscape(text) + "\"}";

        char* pcmBuf = nullptr;
        size_t pcmBytes = 0;
        if (!postOpenAI("/v1/audio/speech", config.ai_api_key,
                        payload.c_str(), payload.length(), "application/json", "OpenAI TTS",
                        &pcmBuf, pcmBytes, outError)) {
            return false;
        }

        if (pcmBytes < 2) {
            free(pcmBuf);
            outError = "OpenAI TTS audio vuoto";
            return false;
        }

        result.audioPcm        = (int16_t*)pcmBuf;
        result.audioSamples    = (int)(pcmBytes / 2);
        result.audioSampleRate = 24000;
        return true;
    }
};

#endif
