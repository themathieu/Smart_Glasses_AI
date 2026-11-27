#ifndef GEMINI_PROVIDER_H
#define GEMINI_PROVIDER_H

#include "ai_provider.h"
#include "json_helpers.h"

// =====================================================================
//  PROVIDER GOOGLE GEMINI: Vision + Audio -> Testo -> Audio TTS (PCM)
// =====================================================================

class GeminiProvider : public IAIProvider {
public:
    const char* getName() const override {
        return "Google Gemini";
    }

    bool testConnection(const AppConfig& config) override {
        if (!hasValidApiKey(config)) {
            Serial.println("[GEMINI PING] API Key non configurata.");
            return false;
        }
        const char* pingBody = "{\"contents\":[{\"parts\":[{\"text\":\"Rispondi solo: OK\"}]}],"
                               "\"generationConfig\":{\"maxOutputTokens\":10}}";
        int code = 0;
        char* resp = nullptr;
        size_t len = 0;
        Serial.printf("[GEMINI PING] Verifica connessione a '%s'...\n", config.ai_model.c_str());

        bool ok = postGeminiJson(config.ai_model, config.ai_api_key, pingBody, strlen(pingBody), code, &resp, len);
        if (ok && resp) {
            if (code == 200) {
                Serial.printf("[GEMINI PING] Connessione OK! Risposta: %s\n", extractJsonStringValue(resp, "text").c_str());
                free(resp);
                return true;
            }
            Serial.printf("[GEMINI PING] HTTP %d: %s\n", code, extractJsonStringValue(resp, "message").c_str());
        }
        if (resp) free(resp);
        return false;
    }

    AIResult processMultimodal(
        const uint8_t* jpegData, size_t jpegLen,
        const uint8_t* wavData,  size_t wavLen,
        const AppConfig& config
    ) override {
        AIResult result;
        if (!hasValidApiKey(config)) {
            result.errorMessage = "API Key Gemini non configurata in settings.txt!";
            return result;
        }

        // Fase 1: Analisi multimodale (Immagine JPEG + Audio WAV -> Testo)
        String answerText, errMsg;
        if (!requestMultimodalAnalysis(jpegData, jpegLen, wavData, wavLen, config, answerText, errMsg)) {
            result.errorMessage = errMsg;
            return result;
        }

        result.textResponse = answerText;
        result.success = true; // Testo ottenuto con successo (salvato anche se TTS dovesse fallire)
        Serial.printf("[GEMINI] Risposta testo: \"%s\"\n", answerText.c_str());

        // Fase 2: Sintesi vocale (Testo -> Audio PCM 16-bit via Gemini TTS)
        if (!requestTextToSpeech(answerText, config, result, errMsg)) {
            Serial.printf("[GEMINI TTS] Avviso: %s (testo comunque salvato su SD)\n", errMsg.c_str());
        }
        return result;
    }

private:
    bool postGeminiJson(const String& model, const String& apiKey, const char* body, size_t bodyLen,
                        int& outHttpCode, char** outRespBuf, size_t& outRespLen) {
        String path = "/v1beta/models/" + model + ":generateContent?key=" + apiKey;
        return postHttpsChunked("generativelanguage.googleapis.com", path, body, bodyLen,
                                outHttpCode, outRespBuf, outRespLen);
    }

    static bool shouldRetryHttp(bool posted, int httpCode) {
        if (!posted) return true;
        return (httpCode == 503 || httpCode == 429 || httpCode == 500 || httpCode == 504 || httpCode == 404);
    }

    // Invia una richiesta POST a Gemini con fallback automatico su una lista di modelli alternativi
    bool postWithFallback(const String& primaryModel, const char* const* fallbacks, size_t fallbackCount,
                          const String& apiKey, const char* body, size_t bodyLen, const char* tag,
                          char** outRespBuf, size_t& outRespLen, String& outError) {
        int httpCode = 0;
        *outRespBuf = nullptr;
        outRespLen  = 0;

        bool posted = postGeminiJson(primaryModel, apiKey, body, bodyLen, httpCode, outRespBuf, outRespLen);

        if (shouldRetryHttp(posted, httpCode) && httpCode != 200) {
            String errReason = *outRespBuf ? extractJsonStringValue(*outRespBuf, "message") : "timeout o errore rete";
            Serial.printf("[%s] Modello '%s' non disponibile (HTTP %d: %s).\n",
                          tag, primaryModel.c_str(), httpCode, errReason.c_str());

            for (size_t i = 0; i < fallbackCount; i++) {
                const char* fb = fallbacks[i];
                if (!fb || fb[0] == '\0' || primaryModel.equalsIgnoreCase(fb)) continue;

                if (*outRespBuf) { free(*outRespBuf); *outRespBuf = nullptr; }
                Serial.printf("[%s] Fallback automatico su '%s'...\n", tag, fb);

                posted = postGeminiJson(fb, apiKey, body, bodyLen, httpCode, outRespBuf, outRespLen);
                if (posted && httpCode == 200) {
                    Serial.printf("[%s] Successo con modello di fallback '%s'!\n", tag, fb);
                    break;
                }
            }
        }

        if (!posted || !*outRespBuf) {
            if (*outRespBuf) { free(*outRespBuf); *outRespBuf = nullptr; }
            outError = "Connessione HTTPS fallita su tutti i modelli";
            return false;
        }
        if (httpCode != 200) {
            String apiMsg = extractJsonStringValue(*outRespBuf, "message");
            outError = "HTTP " + String(httpCode) + (apiMsg.length() ? (": " + apiMsg) : "");
            free(*outRespBuf);
            *outRespBuf = nullptr;
            return false;
        }
        return true;
    }

    // Costruisce il JSON multimodale (immagine + WAV + system prompt) direttamente in PSRAM
    bool buildMultimodalJson(const uint8_t* jpegData, size_t jpegLen,
                             const uint8_t* wavData,  size_t wavLen,
                             const AppConfig& config,
                             PsramBufferStream& outJson, String& outError) {
        Serial.printf("[GEMINI] Codifica Base64 (Foto: %u B, Audio: %u B)...\n", jpegLen, wavLen);

        size_t b64ImgLen = 0, b64AudLen = 0;
        char* b64Img = base64EncodePSRAM(jpegData, jpegLen, &b64ImgLen);
        char* b64Aud = base64EncodePSRAM(wavData, wavLen, &b64AudLen);
        if (!b64Img || !b64Aud) {
            if (b64Img) free(b64Img);
            if (b64Aud) free(b64Aud);
            outError = "Memoria PSRAM insufficiente per codifica Base64";
            return false;
        }

        if (!outJson.begin(b64ImgLen + b64AudLen + 2048)) {
            free(b64Img);
            free(b64Aud);
            outError = "Memoria PSRAM insufficiente per JSON multimodale";
            return false;
        }

        outJson.print("{\"systemInstruction\":{\"parts\":[{\"text\":\"");
        outJson.print(jsonEscape(config.system_prompt));
        outJson.print("\"}]},\"contents\":[{\"parts\":[");
        outJson.print("{\"inlineData\":{\"mimeType\":\"image/jpeg\",\"data\":\"");
        outJson.write((const uint8_t*)b64Img, b64ImgLen);
        outJson.print("\"}},{\"inlineData\":{\"mimeType\":\"audio/wav\",\"data\":\"");
        outJson.write((const uint8_t*)b64Aud, b64AudLen);
        outJson.print("\"}},{\"text\":\"Osserva l'immagine e rispondi alla domanda vocale dell'utente.\"}");
        outJson.print("]}],\"generationConfig\":{\"temperature\":0.4,\"maxOutputTokens\":250}}");

        free(b64Img);
        free(b64Aud);
        return true;
    }

    // Costruisce il payload JSON per la sintesi vocale TTS
    bool buildTtsJson(const String& text, const String& voice,
                      PsramBufferStream& outJson, String& outError) {
        if (!outJson.begin(text.length() * 2 + 512)) {
            outError = "Memoria PSRAM insufficiente per richiesta TTS";
            return false;
        }
        outJson.print("{\"contents\":[{\"parts\":[{\"text\":\"");
        outJson.print(jsonEscape(text));
        outJson.print("\"}]}],\"generationConfig\":{\"responseModalities\":[\"AUDIO\"],");
        outJson.print("\"speechConfig\":{\"voiceConfig\":{\"prebuiltVoiceConfig\":{\"voiceName\":\"");
        outJson.print(jsonEscape(voice));
        outJson.print("\"}}}}}");
        return true;
    }

    // Estrae sample rate e campioni PCM 16-bit dalla risposta JSON del TTS
    bool parseTtsAudio(const char* respBuf, AIResult& result, String& outError) {
        String mime = extractJsonStringValue(respBuf, "mimeType");
        uint32_t rate = 24000;
        int ratePos = mime.indexOf("rate=");
        if (ratePos >= 0) {
            uint32_t parsed = (uint32_t)mime.substring(ratePos + 5).toInt();
            if (parsed >= 8000 && parsed <= 48000) rate = parsed;
        }

        const char* b64Start = nullptr;
        size_t b64Len = 0;
        if (!findJsonStringSpan(respBuf, "data", &b64Start, &b64Len) || b64Len == 0) {
            outError = "Campo audio 'data' non trovato nella risposta TTS";
            return false;
        }

        size_t pcmBytes = 0;
        uint8_t* pcmRaw = base64DecodePSRAM(b64Start, b64Len, &pcmBytes);
        if (!pcmRaw || pcmBytes < 2) {
            if (pcmRaw) free(pcmRaw);
            outError = "Decodifica Base64 audio TTS fallita";
            return false;
        }

        result.audioPcm        = (int16_t*)pcmRaw;
        result.audioSamples    = (int)(pcmBytes / 2);
        result.audioSampleRate = rate;

        Serial.printf("[GEMINI TTS] Audio pronto: %d campioni @ %u Hz (%.1f sec)\n",
                      result.audioSamples, result.audioSampleRate,
                      (float)result.audioSamples / result.audioSampleRate);
        return true;
    }

    bool requestMultimodalAnalysis(
        const uint8_t* jpegData, size_t jpegLen,
        const uint8_t* wavData,  size_t wavLen,
        const AppConfig& config,
        String& outText, String& outError
    ) {
        PsramBufferStream jsonBody;
        if (!buildMultimodalJson(jpegData, jpegLen, wavData, wavLen, config, jsonBody, outError)) {
            return false;
        }

        Serial.printf("[GEMINI] Invio richiesta multimodale a '%s' (%u KB)...\n",
                      config.ai_model.c_str(), jsonBody.length / 1024);

        const char* fallbacks[] = {
            config.ai_fallback_model.c_str(),
            "gemini-2.5-flash",
            "gemini-3.5-flash-lite",
            "gemini-2.0-flash"
        };

        char* respBuf = nullptr;
        size_t respLen = 0;
        bool ok = postWithFallback(config.ai_model, fallbacks, 4, config.ai_api_key,
                                   jsonBody.data, jsonBody.length, "GEMINI",
                                   &respBuf, respLen, outError);
        jsonBody.release();
        if (!ok) return false;

        outText = extractJsonStringValue(respBuf, "text");
        free(respBuf);

        if (outText.length() == 0) {
            outError = "Risposta vuota o non interpretabile dal modello";
            return false;
        }
        return true;
    }

    bool requestTextToSpeech(const String& text, const AppConfig& config,
                             AIResult& result, String& outError) {
        String voice    = config.ai_voice.length() > 0 ? config.ai_voice : "Kore";
        String ttsModel = config.ai_tts_model.length() > 0 ? config.ai_tts_model : "gemini-3.8-flash-tts";

        PsramBufferStream jsonBody;
        if (!buildTtsJson(text, voice, jsonBody, outError)) {
            return false;
        }

        Serial.printf("[GEMINI TTS] Sintesi vocale con '%s' (voce: %s)...\n",
                      ttsModel.c_str(), voice.c_str());

        const char* fallbacks[] = {
            "gemini-3.8-flash-tts",
            "gemini-2.5-flash-preview-tts",
            "gemini-3.8-flash-lite-tts"
        };

        char* respBuf = nullptr;
        size_t respLen = 0;
        bool ok = postWithFallback(ttsModel, fallbacks, 3, config.ai_api_key,
                                   jsonBody.data, jsonBody.length, "GEMINI TTS",
                                   &respBuf, respLen, outError);
        jsonBody.release();
        if (!ok) {
            outError = "TTS " + outError;
            return false;
        }

        bool parsed = parseTtsAudio(respBuf, result, outError);
        free(respBuf);
        return parsed;
    }
};

#endif
