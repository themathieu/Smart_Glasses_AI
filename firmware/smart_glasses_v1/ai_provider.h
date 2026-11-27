#ifndef AI_PROVIDER_H
#define AI_PROVIDER_H

#include <Arduino.h>
#include "config.h"

// =====================================================================
//  ASTRAZIONE PROVIDER AI: Interfaccia indipendente dal servizio cloud
// =====================================================================

// Risposta standardizzata restituita da qualsiasi provider AI
struct AIResult {
    bool     success         = false;
    String   textResponse    = "";      // Testo della risposta generata
    int16_t* audioPcm        = nullptr; // Audio PCM 16-bit mono allocato in PSRAM (pronto per I2S)
    int      audioSamples    = 0;       // Numero campioni audio
    uint32_t audioSampleRate = 24000;   // Frequenza campionamento risposta vocale (Hz)
    String   errorMessage    = "";      // Dettaglio errore in caso di fallimento
};

// Verifica che la chiave API sia stata configurata dall'utente in settings.txt
inline bool hasValidApiKey(const AppConfig& config) {
    return config.ai_api_key.length() > 0 && !config.ai_api_key.startsWith("inserisci_");
}

// Libera in sicurezza il buffer audio della risposta AI
inline void freeAIResult(AIResult& res) {
    if (res.audioPcm) {
        free(res.audioPcm);
        res.audioPcm = nullptr;
    }
    res.audioSamples = 0;
}

// Interfaccia astratta (Strategy Pattern) che ogni servizio cloud deve implementare.
// Il resto del firmware dialoga SOLO con IAIProvider, restando agnostico al servizio scelto.
class IAIProvider {
public:
    virtual ~IAIProvider() {}

    // Nome leggibile del provider (es. "Google Gemini", "OpenAI", "Custom Server")
    virtual const char* getName() const = 0;

    // Test rapido opzionale di connettività e API key all'avvio
    virtual bool testConnection(const AppConfig& config) { return true; }

    // Elabora foto JPEG + prompt vocale WAV e restituisce testo + audio PCM pronto da riprodurre
    virtual AIResult processMultimodal(
        const uint8_t* jpegData, size_t jpegLen,
        const uint8_t* wavData,  size_t wavLen,
        const AppConfig& config
    ) = 0;
};

#endif
