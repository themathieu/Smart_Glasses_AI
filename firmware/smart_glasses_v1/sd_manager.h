#ifndef SD_MANAGER_H
#define SD_MANAGER_H

#include "FS.h"
#include "SD_MMC.h"
#include "config.h"
#include "audio_manager.h"

// =====================================================================
//  GESTORE MICROSD: Inizializzazione, Cartelle, Configurazione, File
// =====================================================================

// Monta la MicroSD in modalità SDMMC 1-bit a 20MHz (stabile con PSRAM e I2S)
bool initSD() {
    Serial.println("[SD] Configurazione pin e montaggio MicroSD...");
    Serial.flush();
    SD_MMC.setPins(PIN_SD_CLK, PIN_SD_CMD, PIN_SD_D0);
    if (!SD_MMC.begin("/sdcard", true, false, SDMMC_FREQ_DEFAULT)) {
        Serial.println("[SD] ERRORE: MicroSD non montata!");
        return false;
    }
    Serial.printf("[SD] MicroSD montata. Capacità: %llu MB\n",
                  SD_MMC.totalBytes() / (1024 * 1024));
    return true;
}

// Crea la struttura di cartelle sul disco se non esistono
void createFolderStructure() {
    const char* dirs[] = {PATH_ROOT, PATH_CAPTURES, PATH_RESPONSES, PATH_CONFIG, PATH_LOGS};
    for (const char* dir : dirs) {
        if (!SD_MMC.exists(dir)) {
            SD_MMC.mkdir(dir);
            Serial.printf("[SD] Cartella creata: %s\n", dir);
        }
    }
}

// Scrive il file di configurazione template sulla SD (primo avvio)
void createDefaultConfig() {
    if (SD_MMC.exists(PATH_SETTINGS)) return; // Esiste già, non sovrascrivere

    File f = SD_MMC.open(PATH_SETTINGS, FILE_WRITE);
    if (!f) {
        Serial.println("[SD] ERRORE: Impossibile creare settings.txt!");
        return;
    }

    f.println("# =============================================");
    f.println("# Configurazione Smart Glasses AI");
    f.println("# Modifica i valori e riavvia la scheda.");
    f.println("# =============================================");
    f.println();
    f.println("# WiFi");
    f.println("WIFI_SSID=NomeDellaRete");
    f.println("WIFI_PASS=PasswordDellaRete");
    f.println();
    f.println("# Provider AI (gemini, openai)");
    f.println("AI_PROVIDER=gemini");
    f.println("AI_API_KEY=inserisci_la_tua_api_key_qui");
    f.println("AI_MODEL=gemini-3.5-flash");
    f.println("AI_FALLBACK_MODEL=gemini-2.5-flash");
    f.println("AI_TTS_MODEL=gemini-3.8-flash-tts");
    f.println("AI_VOICE=Kore");
    f.println("AI_LANGUAGE=it");
    f.println("# Impostazioni Fotocamera (HD, UXGA, SXGA, SVGA, VGA)");
    f.println("CAM_RESOLUTION=HD");
    f.println("CAM_QUALITY=8");
    f.println("CAM_HMIRROR=1");
    f.println("CAM_VFLIP=0");
    f.println();
    f.println("# Configurazione Server Locale PC (se AI_PROVIDER=local)");
    f.println("LOCAL_SERVER_IP=10.25.116.32");
    f.println("LOCAL_SERVER_PORT=8000");
    f.close();

    Serial.println("[SD] File di configurazione template creato: settings.txt");
    Serial.println("[SD] >>> RIMUOVI LA MICROSD, MODIFICA settings.txt SUL PC, E REINSERISCI. <<<");
}

// Applica una singola coppia chiave=valore alla struct di configurazione
inline void applyConfigOption(AppConfig& config, const String& key, const String& value) {
    if      (key == "WIFI_SSID")         config.wifi_ssid         = value;
    else if (key == "WIFI_PASS")         config.wifi_pass         = value;
    else if (key == "AI_PROVIDER")       config.ai_provider       = value;
    else if (key == "AI_API_KEY")        config.ai_api_key        = value;
    else if (key == "AI_MODEL")          config.ai_model          = value;
    else if (key == "AI_FALLBACK_MODEL") config.ai_fallback_model = value;
    else if (key == "AI_TTS_MODEL")      config.ai_tts_model      = value;
    else if (key == "AI_VOICE")          config.ai_voice          = value;
    else if (key == "AI_LANGUAGE")       config.ai_language       = value;
    else if (key == "CAM_RESOLUTION")    config.cam_resolution    = value;
    else if (key == "CAM_QUALITY")       config.cam_quality       = value.toInt();
    else if (key == "CAM_HMIRROR")       config.cam_hmirror       = value.toInt();
    else if (key == "CAM_VFLIP")         config.cam_vflip         = value.toInt();
    else if (key == "LOCAL_SERVER_IP")   config.local_server_ip   = value;
    else if (key == "LOCAL_SERVER_PORT") config.local_server_port = value.toInt();
}

// Legge la configurazione da settings.txt sulla SD
AppConfig loadConfig() {
    AppConfig config;
    File f = SD_MMC.open(PATH_SETTINGS, FILE_READ);
    if (!f) {
        Serial.println("[SD] settings.txt non trovato. Creo template...");
        createDefaultConfig();
        return config;
    }

    Serial.println("[SD] Lettura configurazione da settings.txt...");
    while (f.available()) {
        String line = f.readStringUntil('\n');
        line.trim();
        if (line.length() == 0 || line.startsWith("#")) continue;

        int eqPos = line.indexOf('=');
        if (eqPos < 0) continue;

        String key   = line.substring(0, eqPos);
        String value = line.substring(eqPos + 1);
        key.trim();
        value.trim();
        applyConfigOption(config, key, value);
    }
    f.close();

    Serial.printf("[SD] WiFi: '%s' | Modello: %s | Cam: %s (H-Mirror: %d, V-Flip: %d)\n",
                  config.wifi_ssid.c_str(), config.ai_model.c_str(),
                  config.cam_resolution.c_str(), config.cam_hmirror, config.cam_vflip);
    return config;
}

// Calcola l'indice del prossimo file di cattura (auto-incremento)
int getNextCaptureIndex() {
    int maxIdx = 0;
    File dir = SD_MMC.open(PATH_CAPTURES);
    if (!dir) return 1;

    File entry;
    while ((entry = dir.openNextFile())) {
        String name = entry.name();
        // Cerchiamo pattern "img_NNN.jpg"
        int underscore = name.indexOf('_');
        int dot = name.indexOf('.');
        if (underscore > 0 && dot > underscore) {
            int idx = name.substring(underscore + 1, dot).toInt();
            if (idx > maxIdx) maxIdx = idx;
        }
        entry.close();
    }
    dir.close();
    return maxIdx + 1;
}

// Salva un buffer di byte come file (immagine JPEG o generico)
bool saveFile(const char* path, const uint8_t* data, size_t len) {
    File f = SD_MMC.open(path, FILE_WRITE);
    if (!f) {
        Serial.printf("[SD] ERRORE: Impossibile creare %s\n", path);
        return false;
    }
    f.write(data, len);
    f.close();
    Serial.printf("[SD] Salvato: %s (%u byte)\n", path, len);
    return true;
}

// Scrive un file WAV completo su MicroSD riutilizzando fillWavHeader()
bool saveWavFile(const char* path, const int16_t* pcmData, int numSamples, uint32_t sampleRate) {
    uint32_t dataSize = (uint32_t)numSamples * 2;
    uint8_t header[44];
    fillWavHeader(header, dataSize, sampleRate);

    File f = SD_MMC.open(path, FILE_WRITE);
    if (!f) {
        Serial.printf("[SD] ERRORE: Impossibile creare %s\n", path);
        return false;
    }

    f.write(header, 44);
    f.write((const uint8_t*)pcmData, dataSize);
    f.close();

    Serial.printf("[SD] WAV salvato: %s (%u campioni @ %u Hz, %.1f sec)\n",
                  path, numSamples, sampleRate, (float)numSamples / sampleRate);
    return true;
}

// Salva la risposta testuale dell'AI su file
bool saveResponseText(const char* path, const String& text) {
    return saveFile(path, (const uint8_t*)text.c_str(), text.length());
}

// Aggiunge una riga al registro storico su MicroSD
void appendLog(const String& entry) {
    File f = SD_MMC.open(PATH_LOG_FILE, FILE_APPEND);
    if (!f) return;
    f.printf("[%lu ms] %s\n", millis(), entry.c_str());
    f.close();
}

#endif
