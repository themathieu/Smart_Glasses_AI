#include <Arduino.h>
#include "config.h"
#include "audio_manager.h"
#include "sd_manager.h"
#include "camera_manager.h"
#include "wifi_manager.h"
#include "ai_factory.h"

// =====================================================================
//  SMART GLASSES AI v1 - PIPELINE IBRIDA COMPLETA
//  Flusso: Touch (Start) -> Beep + Foto + Ascolto -> Touch (Stop) ->
//          Salvataggio SD -> Invio Cloud AI -> Riproduzione Risposta
// =====================================================================

AppConfig    appConfig;
IAIProvider* aiProvider = nullptr;
bool         lastTouch  = false;

// Gestione termica ed energetica: imposta dinamicamente la frequenza della CPU ESP32-S3.
// A riposo (80 MHz) riduce drasticamente l'assorbimento termico (-300 mW),
// mentre durante l'interazione (240 MHz) garantisce la massima velocità di calcolo e streaming.
inline void setSystemPerformance(bool highPerformance) {
    uint32_t targetMhz = highPerformance ? 240 : 80;
    if (getCpuFrequencyMhz() != targetMhz) {
        setCpuFrequencyMhz(targetMhz);
        Serial.printf("[TERM] CPU impostata a %u MHz (%s)\n",
                      targetMhz, highPerformance ? "Performance 240MHz" : "Eco-Standby 80MHz");
    }
}

void handleCaptureSession() {
    Serial.println("\n==================================================");
    Serial.println("  NUOVA SESSIONE SMART GLASSES AVVIATA");
    Serial.println("==================================================");

    // 1. Suono di avviso avvio + Scatto immediato fotocamera
    playStartBeep();
    CapturedPhoto photo = capturePhoto();
    if (!photo.data || photo.size == 0) {
        Serial.println("[ERRORE] Scatto fotografico fallito!");
        playErrorSound();
        return;
    }

    // 2. Registrazione audio continua fino al secondo tocco (o timeout MAX_RECORD_SEC)
    int samples = recordUntilTouch();
    playStopBeep();

    // Se la registrazione è troppo breve (< 0.25s, es. tocco accidentale), annulliamo
    if (samples < AUDIO_SAMPLE_RATE / 4) {
        Serial.println("[AVVISO] Registrazione troppo breve: sessione annullata.");
        freePhoto(photo);
        playErrorSound();
        return;
    }

    // 3. Salvataggio ordinato su MicroSD (/glasses/captures/...)
    int idx = getNextCaptureIndex();
    char imgPath[64];
    char audPath[64];
    char respTxtPath[64];
    char respWavPath[64];

    snprintf(imgPath, sizeof(imgPath), "%s/img_%03d.jpg", PATH_CAPTURES, idx);
    snprintf(audPath, sizeof(audPath), "%s/aud_%03d.wav", PATH_CAPTURES, idx);
    snprintf(respTxtPath, sizeof(respTxtPath), "%s/resp_%03d.txt", PATH_RESPONSES, idx);
    snprintf(respWavPath, sizeof(respWavPath), "%s/resp_%03d.wav", PATH_RESPONSES, idx);

    saveFile(imgPath, photo.data, photo.size);
    saveWavFile(audPath, audioRecBuffer, samples, AUDIO_SAMPLE_RATE);

    // 4. Verifica Wi-Fi e preparazione pacchetto WAV in PSRAM per il Cloud
    if (!ensureWiFiConnected(appConfig)) {
        Serial.println("[CLOUD] Wi-Fi assente: catture salvate solo in locale su MicroSD.");
        appendLog("Sessione #" + String(idx) + " salvata solo in locale (Wi-Fi assente)");
        freePhoto(photo);
        playErrorSound();
        return;
    }

    size_t wavLen = 0;
    uint8_t* wavBuf = buildWavBufferInPSRAM(audioRecBuffer, samples, AUDIO_SAMPLE_RATE, &wavLen);
    if (!wavBuf) {
        freePhoto(photo);
        playErrorSound();
        return;
    }

    // 5. Invio al provider AI configurato (manteniamo Wi-Fi attivo senza sleep fino a fine riproduzione)
    setWiFiPowerSave(false);
    Serial.printf("[CLOUD] Invio cattura #%03d a '%s'...\n", idx, aiProvider->getName());
    AIResult result = aiProvider->processMultimodal(
        photo.data, photo.size,
        wavBuf, wavLen,
        appConfig
    );

    // Liberiamo subito i buffer di input in PSRAM
    freePhoto(photo);
    free(wavBuf);

    // 6. Gestione risposta: salvataggio su SD + riproduzione su trasduttore osseo
    if (result.success) {
        saveResponseText(respTxtPath, result.textResponse);
        appendLog("Sessione #" + String(idx) + " [" + String(aiProvider->getName()) + "]: " + result.textResponse);

        if (result.audioPcm && result.audioSamples > 0) {
            saveWavFile(respWavPath, result.audioPcm, result.audioSamples, result.audioSampleRate);
            playSuccessBeep();
            delay(100);
            Serial.println("[PLAY] Riproduzione risposta AI sul trasduttore osseo...");
            playPCM16(result.audioPcm, result.audioSamples, result.audioSampleRate, PLAYBACK_VOLUME);
            Serial.println("[PLAY] Riproduzione completata!");
        } else {
            // Testo ricevuto ma audio TTS non disponibile
            playSuccessBeep();
        }
    } else {
        Serial.printf("[CLOUD] ERRORE: %s\n", result.errorMessage.c_str());
        appendLog("Sessione #" + String(idx) + " ERRORE: " + result.errorMessage);
        playErrorSound();
    }

    setWiFiPowerSave(true); // Riattiva risparmio energetico Wi-Fi solo ORA che la riproduzione e' terminata
    freeAIResult(result);
    Serial.println("==================================================");
    Serial.println("-> PRONTO! Tocca il sensore per una nuova domanda.");
}

void setup() {
    Serial.begin(115200);
    delay(1200);

    Serial.println("\n==================================================");
    Serial.println("       SMART GLASSES AI - FIRMWARE v1.0");
    Serial.println("==================================================");

    pinMode(PIN_TOUCH, INPUT_PULLDOWN);

    // 1. Verifica PSRAM (obbligatoria per foto + buffer audio + TLS/Base64)
    if (!psramFound()) {
        Serial.println("[CRITICO] PSRAM non trovata! Abilita 'OPI PSRAM' in Arduino IDE.");
        while (1) delay(1000);
    }
    Serial.printf("[SYS] PSRAM disponibile: %u MB\n", ESP.getPsramSize() / (1024 * 1024));
    Serial.flush();

    // 2. Inizializza MicroSD, cartelle e configurazione settings.txt (PRIMA di I2S/Camera!)
    if (!initSD()) {
        Serial.println("[CRITICO] MicroSD richiesta per salvare dati e configurazione!");
        while (1) delay(1000);
    }
    createFolderStructure();
    appConfig = loadConfig();
    Serial.flush();

    // 3. Alloca buffer audio in PSRAM e inizializza I2S
    if (!allocateAudioBuffer() || !initI2S()) {
        Serial.println("[CRITICO] Inizializzazione Audio fallita!");
        while (1) delay(1000);
    }
    Serial.flush();

    // 4. Inizializza Fotocamera con le impostazioni lette da SD (risoluzione, flip, mirror)
    if (!initCamera(appConfig)) {
        Serial.println("[CRITICO] Inizializzazione Fotocamera fallita!");
        playErrorSound();
        while (1) delay(1000);
    }
    Serial.flush();

    // 5. Istanzia il Provider AI scelto in settings.txt
    aiProvider = createAIProvider(appConfig.ai_provider);
    Serial.printf("[AI] Provider attivo: %s (Modello: %s)\n",
                  aiProvider->getName(), appConfig.ai_model.c_str());

    // 6. Connessione Wi-Fi + Ping rapido all'API AI
    if (initWiFi(appConfig)) {
        setWiFiPowerSave(false);
        aiProvider->testConnection(appConfig);
        setWiFiPowerSave(true);
    }

    // 7. Segnale acustico di sistema pronto
    playStartupChime();
    setSystemPerformance(false); // Entra in modalità Eco-Standby a 80 MHz per mantenere fresca la scheda
    Serial.println("\n[PRONTO] Tocca il sensore per scattare e iniziare a parlare!");
}

void loop() {
    bool currentTouch = (digitalRead(PIN_TOUCH) == HIGH);

    // Rileva primo tocco (fronte di salita) per avviare la sessione
    if (currentTouch && !lastTouch) {
        setSystemPerformance(true); // Massima frequenza (240 MHz) per scatto, cloud e riproduzione TTS
        handleCaptureSession();
        setSystemPerformance(false); // Torna subito a 80 MHz a riposo per abbattere il calore

        // Assicuriamoci che il dito sia sollevato prima di tornare in ascolto
        while (digitalRead(PIN_TOUCH) == HIGH) {
            delay(20);
        }
        delay(300);
        lastTouch = false;
        return;
    }

    lastTouch = currentTouch;
    delay(20);
}
