#include <Arduino.h>
#include "FS.h"
#include "SD_MMC.h"

// ==============================================================
// PINOUT SLOT MICROSD HARDWARE SU ESP32-S3-CAM (Bus SDMMC a 1-bit)
// ==============================================================
// Su quasi tutte le schede ESP32-S3-CAM lo slot integrato è cablato così:
#define SD_MMC_CMD_PIN  38
#define SD_MMC_CLK_PIN  39
#define SD_MMC_D0_PIN   40

void setup() {
    Serial.begin(115200);
    delay(1000);

    Serial.println("\n==========================================");
    Serial.println("  SMART GLASSES - COLLAUDO SLOT MICROSD   ");
    Serial.println("==========================================");

    // 1. Assegnazione esplicita dei pin SDMMC per ESP32-S3
    if (!SD_MMC.setPins(SD_MMC_CLK_PIN, SD_MMC_CMD_PIN, SD_MMC_D0_PIN)) {
        Serial.println("[ERRORE] Assegnazione pin SD_MMC fallita!");
        return;
    }

    // 2. Inizializzazione in modalità 1-bit (il parametro true finale abilita 1-bit mode)
    // Il mount point è "/sdcard"
    Serial.println("Montaggio MicroSD in corso (modalità 1-bit)...");
    if (!SD_MMC.begin("/sdcard", true)) {
        Serial.println("[FALLITO] Impossibile montare la MicroSD!");
        Serial.println("Verifica che:");
        Serial.println(" 1. La scheda sia inserita a fondo nello slot a scatto.");
        Serial.println(" 2. Sia formattata in FAT32 (cluster 32KB).");
        return;
    }

    // 3. Rilevamento tipo scheda
    uint8_t cardType = SD_MMC.cardType();
    if (cardType == CARD_NONE) {
        Serial.println("[ERRORE] Nessuna scheda SD rilevata nello slot.");
        return;
    }

    Serial.print("[OK] Tipo scheda: ");
    if (cardType == CARD_MMC) Serial.println("MMC");
    else if (cardType == CARD_SD) Serial.println("SDSC");
    else if (cardType == CARD_SDHC) Serial.println("SDHC/SDXC");
    else Serial.println("Sconosciuto");

    // 4. Calcolo dimensioni
    uint64_t totalBytes = SD_MMC.totalBytes();
    uint64_t usedBytes = SD_MMC.usedBytes();
    uint64_t freeBytes = totalBytes - usedBytes;

    Serial.printf("Capacità totale: %llu MB\n", totalBytes / (1024 * 1024));
    Serial.printf("Spazio occupato: %llu MB\n", usedBytes / (1024 * 1024));
    Serial.printf("Spazio libero:   %llu MB\n", freeBytes / (1024 * 1024));

    // 5. Test pratico di Scrittura File
    Serial.println("\n--- Test di Scrittura file su SD ---");
    const char* testPath = "/smart_glasses_test.txt";
    File file = SD_MMC.open(testPath, FILE_WRITE);
    if (!file) {
        Serial.println("[ERRORE] Impossibile creare il file di test!");
        return;
    }

    file.println("Progetto Occhiali Smart AI con ESP32-S3");
    file.println("Test MicroSD: SCRITTURA E LETTURA RIUSCITE CON SUCCESSO!");
    file.printf("Timestamp test: %lu ms dall'avvio\n", millis());
    file.close();
    Serial.println("[OK] File 'smart_glasses_test.txt' scritto correttamente!");

    // 6. Test pratico di Rilettura
    Serial.println("\n--- Test di Lettura file da SD ---");
    file = SD_MMC.open(testPath, FILE_READ);
    if (!file) {
        Serial.println("[ERRORE] Impossibile riaprire il file per la lettura!");
        return;
    }

    Serial.println("Contenuto letto dalla scheda:");
    Serial.println("----------------------------------------");
    while (file.available()) {
        Serial.write(file.read());
    }
    Serial.println("----------------------------------------");
    file.close();

    Serial.println("\n🎉 [SUCCESSO] La MicroSD è pronta all'uso per audio, log e foto!");
}

void loop() {
    // Nessun loop continuo necessario per questo collaudo
    delay(1000);
}
