#include <Arduino.h>

#define TOUCH_PIN 21

void setup() {
    Serial.begin(115200);
    delay(1000);

    Serial.println("\n=================================");
    Serial.println("  TEST ISOLATO: SOLO SENSORE TOUCH ");
    Serial.println("=================================");

    // Proviamo con pull-down interno per evitare che il pin fluttui se il cavo balla
    pinMode(TOUCH_PIN, INPUT_PULLDOWN);
    Serial.println("Pin 21 configurato. Leggo lo stato ogni 300ms...");
}

void loop() {
    int val = digitalRead(TOUCH_PIN);

    if (val == HIGH) {
        Serial.println(">>> STATO: [ 1 - TOCCATO ] <<< (Luce Touch Accesa)");
    } else {
        Serial.println("    Stato: [ 0 - Libero  ]     (Luce Touch Spenta)");
    }

    delay(300);
}
