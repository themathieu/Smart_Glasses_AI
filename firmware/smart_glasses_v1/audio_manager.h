#ifndef AUDIO_MANAGER_H
#define AUDIO_MANAGER_H

#include "driver/i2s.h"
#include <math.h>
#include "config.h"

// =====================================================================
//  GESTORE AUDIO I2S: Registrazione (INMP441) e Riproduzione (MAX98357A)
// =====================================================================

#define I2S_PORT I2S_NUM_0

// Sample rate attualmente attivo sul controller I2S
static uint32_t currentI2sSampleRate = AUDIO_SAMPLE_RATE;

// Imposta il sample rate I2S in modo pulito solo quando necessario (evita click/pop)
inline void ensureI2sSampleRate(uint32_t targetRate) {
    if (currentI2sSampleRate != targetRate) {
        i2s_set_sample_rates(I2S_PORT, targetRate);
        currentI2sSampleRate = targetRate;
        delay(10);
    }
}

// Buffer globale per la registrazione vocale (allocato in PSRAM nel setup)
int16_t* audioRecBuffer = nullptr;
int      audioRecSamples = 0;       // Numero di campioni effettivamente registrati

// Compila un header WAV standard da 44 byte per audio PCM 16-bit mono
inline void fillWavHeader(uint8_t* header, uint32_t dataSize, uint32_t sampleRate) {
    uint32_t fileSize = 36 + dataSize;
    memcpy(header + 0, "RIFF", 4);
    memcpy(header + 4, &fileSize, 4);
    memcpy(header + 8, "WAVE", 4);
    memcpy(header + 12, "fmt ", 4);
    uint32_t fmtSize = 16;             memcpy(header + 16, &fmtSize, 4);
    uint16_t audioFmt = 1;             memcpy(header + 20, &audioFmt, 2);   // PCM
    uint16_t channels = 1;             memcpy(header + 22, &channels, 2);   // Mono
    uint32_t sr = sampleRate;          memcpy(header + 24, &sr, 4);
    uint32_t byteRate = sr * 2;        memcpy(header + 28, &byteRate, 4);
    uint16_t blockAlign = 2;           memcpy(header + 32, &blockAlign, 2);
    uint16_t bps = 16;                 memcpy(header + 34, &bps, 2);        // 16-bit
    memcpy(header + 36, "data", 4);
    memcpy(header + 40, &dataSize, 4);
}

// Inizializza il driver I2S in modalità Full-Duplex (TX + RX)
bool initI2S() {
    i2s_config_t i2s_config = {
        .mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX | I2S_MODE_RX),
        .sample_rate = AUDIO_SAMPLE_RATE,
        .bits_per_sample = I2S_BITS_PER_SAMPLE_32BIT, // INMP441 richiede slot a 32-bit
        .channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT,
        .communication_format = I2S_COMM_FORMAT_STAND_I2S,
        .intr_alloc_flags = ESP_INTR_FLAG_LEVEL1,
        .dma_buf_count = 6,
        .dma_buf_len = 128,
        .use_apll = false,
        .tx_desc_auto_clear = true,
        .fixed_mclk = 0
    };

    i2s_pin_config_t pin_config = {
        .bck_io_num   = PIN_I2S_BCLK,
        .ws_io_num    = PIN_I2S_LRC,
        .data_out_num = PIN_I2S_DOUT,
        .data_in_num  = PIN_I2S_DIN
    };

    esp_err_t err = i2s_driver_install(I2S_PORT, &i2s_config, 0, NULL);
    if (err != ESP_OK) {
        Serial.printf("[AUD] ERRORE driver I2S: 0x%x\n", err);
        return false;
    }

    i2s_set_pin(I2S_PORT, &pin_config);
    i2s_zero_dma_buffer(I2S_PORT);

    Serial.println("[AUD] Driver I2S Full-Duplex inizializzato.");
    return true;
}

// Alloca il buffer di registrazione in PSRAM
bool allocateAudioBuffer() {
    int maxSamples = MAX_RECORD_SEC * AUDIO_SAMPLE_RATE;
    audioRecBuffer = (int16_t*)ps_malloc(maxSamples * sizeof(int16_t));
    if (!audioRecBuffer) {
        Serial.println("[AUD] ERRORE: Memoria PSRAM insufficiente per il buffer audio!");
        return false;
    }
    Serial.printf("[AUD] Buffer audio allocato in PSRAM: %d KB (max %d sec)\n",
                  (maxSamples * 2) / 1024, MAX_RECORD_SEC);
    return true;
}

// --- RIPRODUZIONE SUONI DI FEEDBACK ---

// Genera un tono sinusoidale con inviluppo morbido (fade-in/out)
void playTone(float freqHz, int durationMs, float vol = PLAYBACK_VOLUME) {
    ensureI2sSampleRate(AUDIO_SAMPLE_RATE);

    int totalSamples = (AUDIO_SAMPLE_RATE * durationMs) / 1000;
    int32_t buffer[128];
    int samplesPerCycle = (int)(AUDIO_SAMPLE_RATE / freqHz);

    int idx = 0;
    while (idx < totalSamples) {
        int chunk = min(64, totalSamples - idx);
        for (int i = 0; i < chunk; i++) {
            int ci = idx + i;
            float env = 1.0f;
            int fade = totalSamples / 6;
            if (ci < fade) env = (float)ci / fade;
            else if (ci > totalSamples - fade) env = (float)(totalSamples - ci) / fade;

            float rad = (2.0f * M_PI * ci) / samplesPerCycle;
            int32_t s = (int32_t)(sin(rad) * 2147483647.0f * vol * env);
            buffer[i * 2]     = s;
            buffer[i * 2 + 1] = s;
        }
        size_t written;
        i2s_write(I2S_PORT, buffer, chunk * 8, &written, portMAX_DELAY);
        idx += chunk;
    }
    int32_t silence[128] = {0};
    size_t w;
    for (int b = 0; b < 4; b++) {
        i2s_write(I2S_PORT, silence, sizeof(silence), &w, portMAX_DELAY);
    }
}

void playStartBeep() {
    playTone(1200.0f, 80, 0.25f);
}

void playStopBeep() {
    playTone(600.0f, 100, 0.25f);
}

void playStartupChime() {
    playTone(880.0f, 80, 0.20f);
    delay(30);
    playTone(1174.66f, 80, 0.20f);
    delay(30);
    playTone(1479.98f, 120, 0.20f);
}

void playErrorSound() {
    playTone(800.0f, 150, 0.25f);
    delay(50);
    playTone(400.0f, 200, 0.25f);
}

void playSuccessBeep() {
    playTone(1318.51f, 60, 0.20f);
    delay(40);
    playTone(1567.98f, 100, 0.20f);
}

// --- REGISTRAZIONE DAL MICROFONO ---

// Registra audio dal microfono INMP441 fino a un nuovo tocco sul sensore o al timeout.
// Restituisce il numero di campioni registrati.
int recordUntilTouch() {
    ensureI2sSampleRate(AUDIO_SAMPLE_RATE);
    int maxSamples = MAX_RECORD_SEC * AUDIO_SAMPLE_RATE;
    int32_t tempBuf[128]; // Buffer I2S temporaneo (32-bit stereo)
    int recorded = 0;

    // Attendi che il dito venga sollevato dal primo tocco (che ha avviato la cattura)
    while (digitalRead(PIN_TOUCH) == HIGH) {
        delay(20);
    }
    delay(100); // Debounce dopo il rilascio

    // Svuota i campioni vecchi accumulati nei buffer DMA RX durante il bip iniziale
    size_t dummyRead;
    for (int d = 0; d < 6; d++) {
        i2s_read(I2S_PORT, tempBuf, sizeof(tempBuf), &dummyRead, 10);
    }

    Serial.println("[AUD] Registrazione in corso... (tocca di nuovo per fermare)");

    while (recorded < maxSamples) {
        // Controlla se l'utente ha toccato di nuovo (stop)
        if (digitalRead(PIN_TOUCH) == HIGH) {
            delay(150); // Debounce
            break;
        }

        size_t bytesRead = 0;
        i2s_read(I2S_PORT, tempBuf, sizeof(tempBuf), &bytesRead, portMAX_DELAY);

        int samples = bytesRead / 8; // 32-bit stereo = 8 byte per campione
        for (int i = 0; i < samples && recorded < maxSamples; i++) {
            int32_t raw = tempBuf[i * 2]; // Canale Sinistro (L/R a GND)
            // Shift >> 14: Converte 24->16 bit con guadagno +12 dB
            audioRecBuffer[recorded++] = (int16_t)(raw >> 14);
        }

        // Stampa progresso ogni ~1 secondo
        if (recorded > 0 && (recorded % AUDIO_SAMPLE_RATE) < samples) {
            Serial.printf("[AUD] ... %d sec registrati\n", recorded / AUDIO_SAMPLE_RATE);
        }
    }

    audioRecSamples = recorded;
    Serial.printf("[AUD] Registrazione completata: %d campioni (%.1f sec)\n",
                  recorded, (float)recorded / AUDIO_SAMPLE_RATE);
    return recorded;
}

// Crea in PSRAM un buffer WAV completo (44-byte header + dati PCM) pronto per l'invio API.
// IMPORTANTE: Liberare con free() dopo l'uso!
uint8_t* buildWavBufferInPSRAM(const int16_t* pcmData, int numSamples, uint32_t sampleRate, size_t* outTotalLen) {
    uint32_t dataSize = (uint32_t)numSamples * 2;
    size_t totalLen = 44 + dataSize;
    uint8_t* wavBuf = (uint8_t*)ps_malloc(totalLen);
    if (!wavBuf) {
        Serial.println("[AUD] ERRORE: PSRAM insufficiente per pacchetto WAV!");
        return nullptr;
    }

    fillWavHeader(wavBuf, dataSize, sampleRate);
    memcpy(wavBuf + 44, pcmData, dataSize);
    *outTotalLen = totalLen;
    return wavBuf;
}

// --- RIPRODUZIONE AUDIO PCM ---

// Riproduce campioni PCM 16-bit mono sul trasduttore osseo (supporta qualsiasi sampleRate, es. 24000 Hz per TTS)
void playPCM16(const int16_t* data, int numSamples, uint32_t sampleRate = AUDIO_SAMPLE_RATE, float vol = PLAYBACK_VOLUME) {
    if (!data || numSamples <= 0) return;

    // Assicura il sample rate corretto per la traccia TTS (es. 24000 Hz)
    ensureI2sSampleRate(sampleRate);

    // Rampa di fade-in (5 ms) e fade-out (35 ms) per eliminare lo scatto/pop a fine messaggio
    int fadeInSamples  = min((int)(sampleRate * 0.005f), numSamples / 10);
    int fadeOutSamples = min((int)(sampleRate * 0.035f), numSamples / 4);
    if (fadeOutSamples < 32 && numSamples >= 32) fadeOutSamples = 32;
    int fadeOutStart   = numSamples - fadeOutSamples;

    int32_t outBuf[128];
    int played = 0;

    while (played < numSamples) {
        int chunk = min(64, numSamples - played);
        for (int i = 0; i < chunk; i++) {
            int idx = played + i;
            float scaled = (float)data[idx] * vol;

            // Fade-in morbido all'inizio
            if (idx < fadeInSamples && fadeInSamples > 0) {
                scaled *= ((float)idx / (float)fadeInSamples);
            }
            // Fade-out morbido alla fine che raggiunge dolcemente lo zero (elimina il "pop")
            else if (idx >= fadeOutStart && fadeOutSamples > 0) {
                scaled *= ((float)(numSamples - 1 - idx) / (float)fadeOutSamples);
            }

            scaled = constrain(scaled, -32767.0f, 32767.0f);
            int32_t s = ((int32_t)scaled) << 16;
            outBuf[i * 2]     = s;
            outBuf[i * 2 + 1] = s;
        }
        size_t written;
        i2s_write(I2S_PORT, outBuf, chunk * 8, &written, portMAX_DELAY);
        played += chunk;
    }

    // Svuota completamente la pipeline DMA inviando frame di zero.
    // Questo permette all'amplificatore MAX98357A di riprodurre fino all'ultimo
    // campione senza essere troncato bruscamente a metà buffer DMA.
    int32_t silence[128] = {0}; // 64 campioni stereo a zero
    for (int b = 0; b < 12; b++) { // 12 * 64 = 768 frame stereo (profondità buffer DMA)
        size_t written;
        i2s_write(I2S_PORT, silence, sizeof(silence), &written, portMAX_DELAY);
    }

    // Lascia il tempo al DAC e al MAX98357A di completare l'emissione del silenzio
    delay(40);
    // NOTA: Non azzeriamo violentemente il DMA né resettiamo il clock qui:
    // il ripristino a 16 kHz avverrà in modo trasparente solo al prossimo tocco/beep.
}

#endif
