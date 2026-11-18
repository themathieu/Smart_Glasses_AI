#include <Arduino.h>
#include "driver/i2s.h"
#include <math.h>

// ==========================================
// PINOUT SMART GLASSES (ESP32-S3-N16R8)
// ==========================================
#define I2S_BCLK_PIN    1     // Clock I2S (condiviso tra Mic e Amp)
#define I2S_LRC_PIN     2     // Word Select (condiviso tra Mic e Amp)
#define I2S_DOUT_PIN    41    // Dati in USCITA verso MAX98357A (DIN)
#define I2S_DIN_PIN     42    // Dati in INGRESSO da INMP441 (SD)
#define TOUCH_PIN       21    // Sensore Touch TTP223

#define SAMPLE_RATE     16000 // 16kHz (Standard ideale per riconoscimento vocale AI)
#define I2S_PORT        I2S_NUM_0

// Durata registrazione: 2.5 secondi (40.000 campioni a 16-bit = 80 KB)
#define RECORD_SECONDS  2.5f
#define TOTAL_SAMPLES   ((int)(SAMPLE_RATE * RECORD_SECONDS))

// Buffer in memoria per la registrazione vocale
int16_t* audioBuffer = nullptr;

void setupI2S() {
    // Configurazione Full-Duplex (Master TX + RX sullo stesso clock)
    i2s_config_t i2s_config = {
        .mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX | I2S_MODE_RX),
        .sample_rate = SAMPLE_RATE,
        .bits_per_sample = I2S_BITS_PER_SAMPLE_32BIT, // INMP441 lavora in slot a 32-bit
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
        .bck_io_num = I2S_BCLK_PIN,
        .ws_io_num = I2S_LRC_PIN,
        .data_out_num = I2S_DOUT_PIN,
        .data_in_num = I2S_DIN_PIN
    };

    i2s_driver_install(I2S_PORT, &i2s_config, 0, NULL);
    i2s_set_pin(I2S_PORT, &pin_config);
    i2s_zero_dma_buffer(I2S_PORT);
}

// Genera un breve beep di segnalazione
void playBeep(float freqHz, int durationMs, float vol = 0.30f) {
    int totalSamples = (SAMPLE_RATE * durationMs) / 1000;
    int32_t buffer[128]; // Stereo a 32-bit (64 campioni L+R)
    int samplesPerCycle = (SAMPLE_RATE / freqHz);

    int sampleIndex = 0;
    while (sampleIndex < totalSamples) {
        int chunkSize = min(64, totalSamples - sampleIndex);
        for (int i = 0; i < chunkSize; i++) {
            int currentIdx = sampleIndex + i;
            float rad = (2.0f * M_PI * currentIdx) / samplesPerCycle;
            int32_t s32 = (int32_t)(sin(rad) * 2147483647.0f * vol);
            buffer[i * 2]     = s32;
            buffer[i * 2 + 1] = s32;
        }

        size_t written = 0;
        i2s_write(I2S_PORT, buffer, chunkSize * 8, &written, portMAX_DELAY);
        sampleIndex += chunkSize;
    }

    int32_t silence[64] = {0};
    size_t written = 0;
    i2s_write(I2S_PORT, silence, sizeof(silence), &written, portMAX_DELAY);
}

// Registra l'audio dal microfono INMP441
void recordAudio() {
    Serial.println("\n-----------------------------------------");
    Serial.printf("[REC] REGISTRAZIONE AVVIATA: Parla ora! (%.1f sec)...\n", RECORD_SECONDS);
    playBeep(1200.0f, 70); // Bip acuto: inizio registrazione
    delay(50);

    size_t bytesRead = 0;
    int32_t tempBuffer[128]; // Buffer temporaneo I2S (32-bit stereo)
    int samplesRecorded = 0;

    while (samplesRecorded < TOTAL_SAMPLES) {
        int samplesToRead = min(64, TOTAL_SAMPLES - samplesRecorded);
        // Lettura campioni da DMA
        i2s_read(I2S_PORT, tempBuffer, samplesToRead * 8, &bytesRead, portMAX_DELAY);

        int actualSamples = bytesRead / 8;
        int maxVolumeChunk = 0;

        for (int i = 0; i < actualSamples; i++) {
            // Canale Sinistro (INMP441 con L/R a GND)
            int32_t rawLeft = tempBuffer[i * 2];
            // Estrai i 16-bit più significativi con guadagno
            int16_t sample16 = (int16_t)(rawLeft >> 14);

            audioBuffer[samplesRecorded + i] = sample16;

            int absVal = abs(sample16);
            if (absVal > maxVolumeChunk) maxVolumeChunk = absVal;
        }

        samplesRecorded += actualSamples;

        // Disegna un piccolo VU-meter sul monitor seriale ogni ~1000 campioni
        if (samplesRecorded % 1200 == 0) {
            int bars = map(maxVolumeChunk, 0, 15000, 0, 15);
            bars = constrain(bars, 0, 15);
            Serial.print("[VU-Meter Mic] ");
            for (int b = 0; b < bars; b++) Serial.print("#");
            Serial.println();
        }
    }

    playBeep(600.0f, 90); // Bip grave: fine registrazione
    Serial.println("[REC] Registrazione completata!");
}

// Riproduce l'audio appena registrato nel trasduttore osseo
void playRecordedAudio() {
    Serial.println("[PLAY] RIPRODUZIONE NEL TRASDUTTORE OSSEO...");
    delay(100);

    int32_t outBuffer[128];
    int samplesPlayed = 0;

    while (samplesPlayed < TOTAL_SAMPLES) {
        int chunkSize = min(64, TOTAL_SAMPLES - samplesPlayed);
        for (int i = 0; i < chunkSize; i++) {
            int16_t pcm16 = audioBuffer[samplesPlayed + i];
            // Converti il campione a 16-bit in slot a 32-bit per il DAC MAX98357A
            int32_t sample32 = ((int32_t)pcm16) << 16;
            outBuffer[i * 2]     = sample32;
            outBuffer[i * 2 + 1] = sample32;
        }

        size_t written = 0;
        i2s_write(I2S_PORT, outBuffer, chunkSize * 8, &written, portMAX_DELAY);
        samplesPlayed += chunkSize;
    }

    i2s_zero_dma_buffer(I2S_PORT);
    Serial.println("[PLAY] Fine riproduzione! Pronto per un nuovo test.");
    Serial.println("-----------------------------------------\n");
}

void setup() {
    Serial.begin(115200);
    delay(1000);

    Serial.println("\n==========================================");
    Serial.println(" SMART GLASSES - TEST ECHO VOCALE (WALKIE) ");
    Serial.println("==========================================");

    pinMode(TOUCH_PIN, INPUT_PULLDOWN);

    // Alloca buffer in PSRAM (o SRAM)
    if (psramFound()) {
        audioBuffer = (int16_t*)ps_malloc(TOTAL_SAMPLES * sizeof(int16_t));
        Serial.println("[OK] Buffer audio allocato nella PSRAM!");
    } else {
        audioBuffer = (int16_t*)malloc(TOTAL_SAMPLES * sizeof(int16_t));
        Serial.println("[OK] Buffer audio allocato nella RAM standard.");
    }

    if (!audioBuffer) {
        Serial.println("[ERRORE CRITICO] Memoria insufficiente per il buffer!");
        while (1);
    }

    setupI2S();

    Serial.println("[OK] Setup completato!");
    Serial.println("-> TOCCO SUL SENSORE: Bip acuto -> Parla -> Bip grave -> Riascoltati!");
}

bool lastTouch = false;

void loop() {
    bool currentTouch = (digitalRead(TOUCH_PIN) == HIGH);

    if (currentTouch && !lastTouch) {
        recordAudio();
        playRecordedAudio();
        delay(400); // Pausa post-riproduzione
    }

    lastTouch = currentTouch;
    delay(15);
}
