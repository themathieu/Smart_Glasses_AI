#ifndef CONFIG_H
#define CONFIG_H

// =====================================================================
//  SMART GLASSES AI - CONFIGURAZIONE HARDWARE E PARAMETRI DI SISTEMA
// =====================================================================

// ===== PIN I2S AUDIO (Bus condiviso Microfono/Amplificatore) =====
#define PIN_I2S_BCLK    1       // Bit Clock (SCK del Mic e BCLK dell'Amp)
#define PIN_I2S_LRC     2       // Word Select (WS del Mic e LRC dell'Amp)
#define PIN_I2S_DOUT    41      // Dati in USCITA verso MAX98357A (pin DIN)
#define PIN_I2S_DIN     42      // Dati in INGRESSO da INMP441 (pin SD)

// ===== PIN SENSORE TOUCH =====
#define PIN_TOUCH       21      // Uscita digitale TTP223

// ===== PIN FOTOCAMERA (OV2640 / ESP32-S3-CAM standard) =====
#define PIN_CAM_PWDN    -1
#define PIN_CAM_RESET   -1
#define PIN_CAM_XCLK    15
#define PIN_CAM_SIOD    4
#define PIN_CAM_SIOC    5
#define PIN_CAM_D0      11      // Y2
#define PIN_CAM_D1      9       // Y3
#define PIN_CAM_D2      8       // Y4
#define PIN_CAM_D3      10      // Y5
#define PIN_CAM_D4      12      // Y6
#define PIN_CAM_D5      18      // Y7
#define PIN_CAM_D6      17      // Y8
#define PIN_CAM_D7      16      // Y9
#define PIN_CAM_VSYNC   6
#define PIN_CAM_HREF    7
#define PIN_CAM_PCLK    13

// ===== PIN MICROSD (SDMMC Modalità 1-bit) =====
#define PIN_SD_CMD      38
#define PIN_SD_CLK      39
#define PIN_SD_D0       40

// ===== PARAMETRI AUDIO =====
#define AUDIO_SAMPLE_RATE   16000   // 16 kHz: standard per riconoscimento vocale AI
#define MAX_RECORD_SEC      20      // Durata massima registrazione (secondi)
#define PLAYBACK_VOLUME     0.3f   // Volume riproduzione trasduttore osseo (0.0 - 1.0)

// ===== STRUTTURA CARTELLE SU MICROSD =====
#define PATH_ROOT       "/glasses"
#define PATH_CAPTURES   "/glasses/captures"
#define PATH_RESPONSES  "/glasses/responses"
#define PATH_CONFIG     "/glasses/config"
#define PATH_LOGS       "/glasses/logs"
#define PATH_SETTINGS   "/glasses/config/settings.txt"
#define PATH_LOG_FILE   "/glasses/logs/history.log"

// ===== STRUTTURA CONFIGURAZIONE (letta da settings.txt sulla SD) =====
struct AppConfig {
    String wifi_ssid     = "";
    String wifi_pass     = "";
    String ai_provider       = "gemini";                  // "gemini", "openai", ecc.
    String ai_api_key        = "";
    String ai_model          = "gemini-3.5-flash";        // Modello multimodale primario
    String ai_fallback_model = "gemini-2.5-flash";        // Modello di fallback ultra-stabile (GA)
    String ai_tts_model      = "gemini-3.8-flash-tts";    // Modello Text-to-Speech ufficiale (oppure gemini-2.5-flash-preview-tts)
    String ai_voice          = "Kore";                    // Voce predefinita (Kore, Puck, Zephyr...)
    String ai_language       = "it";
    String system_prompt = "Sei l'assistente AI integrato in un paio di occhiali smart indossabili. "
                           "L'utente ti mostra cosa vede dalla telecamera frontale e ti pone una domanda vocale, "
                            "valuta se la domanda é coerente con la foto a volte potrebbe porre domande non incentrate sulla foto."
                           "Rispondi nella lingua in cui l'utente ti pone la domanda in modo naturale, chiaro e molto conciso, "
                           "senza formattazione markdown o asterischi perché la risposta verrà letta ad alta voce.";

    // Impostazioni Fotocamera OV2640 (configurabili da settings.txt)
    String cam_resolution = "HD";   // "HD" (1280x720 16:9), "UXGA" (1600x1200 2MP max), "SXGA", "SVGA", "VGA"
    int    cam_quality    = 8;      // 6-12 (numeri più bassi = qualità maggiore e meno artefatti JPEG)
    int    cam_hmirror    = 1;      // 1 = corregge effetto specchio orizzontale, 0 = disattivato
    int    cam_vflip      = 0;      // 1 = capovolge sopra/sotto, 0 = disattivato

    // Configurazione Server Locale PC (per AI_PROVIDER=local)
    String local_server_ip   = "10.25.116.32";  // IP Wi-Fi attuale del PC sulla rete realmeC71
    int    local_server_port = 8000;            // Porta HTTP standard
};

#endif
