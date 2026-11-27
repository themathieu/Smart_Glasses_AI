#ifndef LOCAL_PROVIDER_H
#define LOCAL_PROVIDER_H

#include "ai_provider.h"
#include "json_helpers.h"

// =====================================================================
//  PROVIDER SERVER LOCALE PC: Vision (Qwen2.5-VL) + STT (Whisper) + TTS
//  Comunica in tempo reale via HTTP locale LAN (senza crittografia TLS)
// =====================================================================

class LocalProvider : public IAIProvider {
public:
    const char* getName() const override {
        return "Local PC (Qwen2.5-VL)";
    }

    bool testConnection(const AppConfig& config) override {
        Serial.printf("[LOCAL PING] Verifica server locale http://%s:%d/ping...\n",
                      config.local_server_ip.c_str(), config.local_server_port);

        int code = 0;
        char* resp = nullptr;
        size_t len = 0;
        const char* pingBody = "{}";

        bool ok = postHttpPlain(config.local_server_ip.c_str(), config.local_server_port,
                                "/ping", pingBody, strlen(pingBody),
                                code, &resp, len);
        if (ok && resp) {
            if (code == 200) {
                Serial.printf("[LOCAL PING] Server locale OK! %s\n", resp);
                free(resp);
                return true;
            }
            Serial.printf("[LOCAL PING] Risposta HTTP %d dal server locale.\n", code);
            free(resp);
        }
        return false;
    }

    AIResult processMultimodal(
        const uint8_t* jpegData, size_t jpegLen,
        const uint8_t* wavData,  size_t wavLen,
        const AppConfig& config
    ) override {
        AIResult result;

        Serial.printf("[LOCAL] Codifica Base64 in PSRAM (Foto: %u B, Audio: %u B)...\n", jpegLen, wavLen);
        size_t b64ImgLen = 0, b64AudLen = 0;
        char* b64Img = base64EncodePSRAM(jpegData, jpegLen, &b64ImgLen);
        char* b64Aud = base64EncodePSRAM(wavData, wavLen, &b64AudLen);
        if (!b64Img || !b64Aud) {
            if (b64Img) free(b64Img);
            if (b64Aud) free(b64Aud);
            result.errorMessage = "PSRAM insufficiente per Base64";
            return result;
        }

        PsramBufferStream jsonBody;
        if (!jsonBody.begin(b64ImgLen + b64AudLen + 512)) {
            free(b64Img);
            free(b64Aud);
            result.errorMessage = "PSRAM insufficiente per JSON";
            return result;
        }

        jsonBody.print("{\"image\":\"");
        jsonBody.write((const uint8_t*)b64Img, b64ImgLen);
        jsonBody.print("\",\"audio\":\"");
        jsonBody.write((const uint8_t*)b64Aud, b64AudLen);
        jsonBody.print("\"}");

        free(b64Img);
        free(b64Aud);

        Serial.printf("[LOCAL] Invio rapido via LAN HTTP a %s:%d/process (%u KB)...\n",
                      config.local_server_ip.c_str(), config.local_server_port, jsonBody.length / 1024);

        int httpCode = 0;
        char* respBuf = nullptr;
        size_t respLen = 0;

        bool ok = postHttpPlain(config.local_server_ip.c_str(), config.local_server_port,
                                "/process", jsonBody.data, jsonBody.length,
                                httpCode, &respBuf, respLen);

        if (!ok || !respBuf) {
            if (respBuf) free(respBuf);
            result.errorMessage = "Connessione al server locale fallita";
            return result;
        }

        if (httpCode != 200) {
            result.errorMessage = "Server locale HTTP " + String(httpCode);
            free(respBuf);
            return result;
        }

        // Estrai il testo della risposta
        result.textResponse = extractJsonStringValue(respBuf, "text");
        Serial.printf("[LOCAL] Risposta testo: \"%s\"\n", result.textResponse.c_str());
        result.success = true;

        // Estrai l'audio PCM 16-bit generato dal server locale (default nativo 16000 Hz)
        uint32_t sampleRate = (uint32_t)extractJsonIntValue(respBuf, "sample_rate", AUDIO_SAMPLE_RATE);
        if (sampleRate < 8000 || sampleRate > 48000) {
            sampleRate = AUDIO_SAMPLE_RATE;
        }

        const char* b64AudioStart = nullptr;
        size_t b64AudioLen = 0;
        if (findJsonStringSpan(respBuf, "audio", &b64AudioStart, &b64AudioLen) && b64AudioLen > 0) {
            size_t pcmBytes = 0;
            uint8_t* pcmRaw = base64DecodePSRAM(b64AudioStart, b64AudioLen, &pcmBytes);
            if (pcmRaw && pcmBytes >= 2) {
                result.audioPcm        = (int16_t*)pcmRaw;
                result.audioSamples    = (int)(pcmBytes / 2);
                result.audioSampleRate = sampleRate;
                Serial.printf("[LOCAL TTS] Audio pronto: %d campioni @ %u Hz (%.1f sec)\n",
                              result.audioSamples, result.audioSampleRate,
                              (float)result.audioSamples / result.audioSampleRate);
            }
        }

        free(respBuf);
        return result;
    }
};

#endif
