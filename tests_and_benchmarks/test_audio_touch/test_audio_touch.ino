#include <Arduino.h>
#include "driver/i2s.h"
#include <math.h>

// ==========================================
// PINOUT SMART GLASSES (ESP32-S3-N16R8)
// ==========================================
#define I2S_BCLK_PIN    1     // Clock (MAX98357A BCLK)
#define I2S_LRC_PIN     2     // Word Select (MAX98357A LRC)
#define I2S_DOUT_PIN    41    // Dati (MAX98357A DIN)
#define TOUCH_PIN       21    // Touch TTP223 (OUT)

#define SAMPLE_RATE     44100
#define I2S_PORT        I2S_NUM_0

// Volume al 25%: perfetto per evitare crolli di corrente USB e vibrazioni eccessive
#define VOLUME_CHIRP    0.25f 

void setupI2S() {
    i2s_config_t i2s_config = {
        .mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX),
        .sample_rate = SAMPLE_RATE,
        .bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT,
        .channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT,
        .communication_format = I2S_COMM_FORMAT_STAND_I2S,
        .intr_alloc_flags = ESP_INTR_FLAG_LEVEL1,
        .dma_buf_count = 4,
        .dma_buf_len = 128,
        .use_apll = false,
        .tx_desc_auto_clear = true,
        .fixed_mclk = 0
    };

    i2s_pin_config_t pin_config = {
        .bck_io_num = I2S_BCLK_PIN,
        .ws_io_num = I2S_LRC_PIN,
        .data_out_num = I2S_DOUT_PIN,
        .data_in_num = I2S_PIN_NO_CHANGE
    };

    i2s_driver_install(I2S_PORT, &i2s_config, 0, NULL);
    i2s_set_pin(I2S_PORT, &pin_config);
    i2s_zero_dma_buffer(I2S_PORT);
}

// Breve "chirp" acustico (80ms a 1200 Hz): chiaro, tecnologico e consuma pochissima energia
void playChirp() {
    int durationMs = 80;
    float freqHz = 1200.0f;
    int totalSamples = (SAMPLE_RATE * durationMs) / 1000;
    int16_t buffer[128];
    int samplesPerCycle = (SAMPLE_RATE / freqHz);

    int sampleIndex = 0;
    while (sampleIndex < totalSamples) {
        int chunkSize = min(64, totalSamples - sampleIndex);
        for (int i = 0; i < chunkSize; i++) {
            int currentIdx = sampleIndex + i;

            // Inviluppo per eliminare qualsiasi click o scossa meccanica
            float env = 1.0f;
            int fade = totalSamples / 4;
            if (currentIdx < fade) env = (float)currentIdx / fade;
            else if (currentIdx > (totalSamples - fade)) env = (float)(totalSamples - currentIdx) / fade;

            float rad = (2.0f * M_PI * currentIdx) / samplesPerCycle;
            int16_t sample = (int16_t)(sin(rad) * 32767.0f * VOLUME_CHIRP * env);

            buffer[i * 2]     = sample;
            buffer[i * 2 + 1] = sample;
        }

        size_t written = 0;
        i2s_write(I2S_PORT, buffer, chunkSize * 4, &written, portMAX_DELAY);
        sampleIndex += chunkSize;
    }

    // Silenzio assoluto dopo il chirp
    int16_t silence[64] = {0};
    size_t written = 0;
    i2s_write(I2S_PORT, silence, sizeof(silence), &written, portMAX_DELAY);
}

void setup() {
    Serial.begin(115200);
    delay(1000);

    Serial.println("\n==========================================");
    Serial.println("  SMART GLASSES - TOUCH & AUDIO CHIRP     ");
    Serial.println("==========================================");

    // Configurazione pin Touch con pull-down
    pinMode(TOUCH_PIN, INPUT_PULLDOWN);

    // Inizializzazione audio (nessun suono in setup!)
    setupI2S();

    Serial.println("[OK] Sistema pronto e stabile!");
    Serial.println("-> Tocca il sensore per sentire il chirp nel trasduttore.");
}

bool lastTouchState = false;

void loop() {
    bool currentTouchState = (digitalRead(TOUCH_PIN) == HIGH);

    // Rileva SOLO il tocco (fronte di salita: da non toccato a toccato)
    if (currentTouchState && !lastTouchState) {
        Serial.println("\n>>> [TOUCH RILEVATO!] Riproduzione 'Chirp' audio... <<<");
        playChirp();
        delay(250); // Piccolo ritardo per evitare rimbalzi
    }

    lastTouchState = currentTouchState;
    delay(15);
}
