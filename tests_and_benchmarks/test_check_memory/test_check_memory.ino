#include <Arduino.h>

void setup() {
    Serial.begin(115200);
    delay(1500);

    Serial.println("\n==========================================");
    Serial.println("     DIAGNOSTICA MEMORIA ESP32-S3         ");
    Serial.println("==========================================");

    Serial.printf("RAM Interna Totale:   %d Byte (~%d KB)\n", ESP.getHeapSize(), ESP.getHeapSize() / 1024);
    Serial.printf("RAM Interna Libera:   %d Byte (~%d KB)\n", ESP.getFreeHeap(), ESP.getFreeHeap() / 1024);

    if (psramFound()) {
        Serial.printf("\n🎉 PSRAM TROVATA!\n");
        Serial.printf("PSRAM Totale:         %d Byte (~%d MB)\n", ESP.getPsramSize(), ESP.getPsramSize() / (1024 * 1024));
        Serial.printf("PSRAM Libera:         %d Byte (~%d MB)\n", ESP.getFreePsram(), ESP.getFreePsram() / (1024 * 1024));
    } else {
        Serial.println("\n❌ PSRAM NON RICONOSCIUTA DAL SISTEMA!");
        Serial.println("Controlla nel menu Strumenti (Tools) di Arduino IDE:");
        Serial.println("-> PSRAM deve essere impostata su 'OPI PSRAM'");
    }
    Serial.println("==========================================\n");
}

void loop() {
    delay(2000);
}
