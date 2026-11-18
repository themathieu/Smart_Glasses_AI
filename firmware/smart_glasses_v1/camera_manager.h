#ifndef CAMERA_MANAGER_H
#define CAMERA_MANAGER_H

#include "esp_camera.h"
#include <soc/lcd_cam_struct.h>
#include <driver/ledc.h>
#include "config.h"

// =====================================================================
//  GESTORE FOTOCAMERA: Inizializzazione, Cattura e Standby Termico
// =====================================================================

// Struttura per contenere una foto catturata (copia indipendente dal buffer DMA)
struct CapturedPhoto {
    uint8_t* data;      // Puntatore ai byte JPEG (allocato in PSRAM)
    size_t   size;      // Dimensione in byte del JPEG
    uint16_t width;
    uint16_t height;
};

// Stato del clock XCLK per spegnere il sensore quando non scatta
static uint32_t savedCamClkSel   = 0;
static bool     isCameraSleeping = false;

// Mette il sensore OV2640 in standby termico portando il clock XCLK a 0 Hz.
// Evita il blocco del bus I2C causato dal registro 0x09 (COM2) su questo sensore.
inline void cameraSleep() {
    if (isCameraSleeping) return;

    if (savedCamClkSel != 0) {
        LCD_CAM.cam_ctrl.cam_clk_sel = 0; // Taglia sorgente clock su ESP32-S3 LCD_CAM
        LCD_CAM.cam_ctrl.cam_update  = 1;
    } else {
        ledc_timer_pause(LEDC_LOW_SPEED_MODE, LEDC_TIMER_0);
    }

    isCameraSleeping = true;
    Serial.println("[CAM] Sensore in standby clock (XCLK 0 Hz).");
}

// Riattiva istantaneamente il clock XCLK per lo scatto
inline void cameraWake() {
    if (!isCameraSleeping) return;

    if (savedCamClkSel != 0) {
        LCD_CAM.cam_ctrl.cam_clk_sel = savedCamClkSel;
        LCD_CAM.cam_ctrl.cam_update  = 1;
    } else {
        ledc_timer_resume(LEDC_LOW_SPEED_MODE, LEDC_TIMER_0);
    }

    isCameraSleeping = false;
    delay(30); // Breve assestamento PLL del sensore
}

// Mappa il nome della risoluzione letto da settings.txt al framesize_t hardware
inline framesize_t parseFrameSize(const String& resName) {
    struct ResEntry { const char* name; framesize_t size; };
    static const ResEntry kTable[] = {
        { "UXGA", FRAMESIZE_UXGA },
        { "SXGA", FRAMESIZE_SXGA },
        { "HD",   FRAMESIZE_HD   },
        { "SVGA", FRAMESIZE_SVGA },
        { "VGA",  FRAMESIZE_VGA  }
    };
    for (const auto& entry : kTable) {
        if (resName.equalsIgnoreCase(entry.name)) return entry.size;
    }
    return FRAMESIZE_HD;
}

// Scarta N fotogrammi per stabilizzare esposizione/AWB o svuotare il buffer DMA
inline void flushCameraFrames(int count, int delayMs = 20) {
    for (int i = 0; i < count; i++) {
        camera_fb_t* fb = esp_camera_fb_get();
        if (fb) esp_camera_fb_return(fb);
        delay(delayMs);
    }
}

// Applica le regolazioni ottiche e di orientamento sul sensore OV2640
inline void configureSensorSettings(const AppConfig& appConfig) {
    sensor_t* s = esp_camera_sensor_get();
    if (!s) return;

    s->set_whitebal(s, 1);
    s->set_gain_ctrl(s, 1);
    s->set_exposure_ctrl(s, 1);
    s->set_lenc(s, 1);
    s->set_contrast(s, 1);
    s->set_saturation(s, 1);
    s->set_sharpness(s, 1);
    s->set_hmirror(s, appConfig.cam_hmirror);
    s->set_vflip(s, appConfig.cam_vflip);
}

// Inizializza il sensore camera OV2640 in modalità JPEG
bool initCamera(const AppConfig& appConfig = {}) {
    // CRITICO: "= {}" azzera tutti i campi della struct (es. jpeg_buffer_size aggiunto
    // nei nuovi core ESP32 v3.x) evitando valori casuali dallo stack che causano malloc failed!
    camera_config_t config = {};
    config.ledc_channel = LEDC_CHANNEL_0;
    config.ledc_timer   = LEDC_TIMER_0;
    config.pin_d0       = PIN_CAM_D0;
    config.pin_d1       = PIN_CAM_D1;
    config.pin_d2       = PIN_CAM_D2;
    config.pin_d3       = PIN_CAM_D3;
    config.pin_d4       = PIN_CAM_D4;
    config.pin_d5       = PIN_CAM_D5;
    config.pin_d6       = PIN_CAM_D6;
    config.pin_d7       = PIN_CAM_D7;
    config.pin_xclk     = PIN_CAM_XCLK;
    config.pin_pclk     = PIN_CAM_PCLK;
    config.pin_vsync    = PIN_CAM_VSYNC;
    config.pin_href     = PIN_CAM_HREF;
    config.pin_sccb_sda = PIN_CAM_SIOD;
    config.pin_sccb_scl = PIN_CAM_SIOC;
    config.pin_pwdn     = PIN_CAM_PWDN;
    config.pin_reset    = PIN_CAM_RESET;

    config.xclk_freq_hz = 10000000;        // 10 MHz (divide 80 MHz esattamente: evita FB-OVF)
    config.pixel_format = PIXFORMAT_JPEG;
    config.frame_size   = parseFrameSize(appConfig.cam_resolution);
    int q = (appConfig.cam_quality >= 5 && appConfig.cam_quality <= 30) ? appConfig.cam_quality : 8;
    config.jpeg_quality = q;
    config.fb_count     = 1;
    config.fb_location  = CAMERA_FB_IN_PSRAM;
    config.grab_mode    = CAMERA_GRAB_WHEN_EMPTY;

    Serial.printf("[CAM] Avvio camera (%s, q=%d, DRAM libera: %u KB, PSRAM libera: %u KB)...\n",
                  appConfig.cam_resolution.c_str(), q,
                  ESP.getFreeHeap() / 1024, ESP.getFreePsram() / 1024);

    esp_err_t err = esp_camera_init(&config);
    if (err != ESP_OK) {
        Serial.printf("[CAM] ERRORE inizializzazione: 0x%x\n", err);
        return false;
    }

    configureSensorSettings(appConfig);
    flushCameraFrames(2, 50);

    // Salva la sorgente clock impostata da ESP32-S3 LCD_CAM e mette subito in standby
    savedCamClkSel   = LCD_CAM.cam_ctrl.cam_clk_sel;
    isCameraSleeping = false;

    Serial.printf("[CAM] Fotocamera pronta (%s, H-Mirror: %d, V-Flip: %d, Qualita': %d, ClkSel: %u).\n",
                  appConfig.cam_resolution.c_str(), appConfig.cam_hmirror, appConfig.cam_vflip, q, savedCamClkSel);

    cameraSleep();
    return true;
}

// Scatta una foto fresca e ne copia i dati in un buffer PSRAM indipendente.
// IMPORTANTE: Dopo l'uso, liberare la memoria con freePhoto()
CapturedPhoto capturePhoto() {
    CapturedPhoto photo = {nullptr, 0, 0, 0};

    cameraWake();
    flushCameraFrames(2, 20);

    camera_fb_t* fb = nullptr;
    for (int attempt = 0; attempt < 3; attempt++) {
        fb = esp_camera_fb_get();
        if (fb) break;
        delay(50);
    }
    if (!fb) {
        Serial.println("[CAM] ERRORE: Impossibile acquisire il frame!");
        cameraSleep();
        return photo;
    }

    photo.data = (uint8_t*)ps_malloc(fb->len);
    if (!photo.data) {
        Serial.println("[CAM] ERRORE: Memoria PSRAM insufficiente per la foto!");
        esp_camera_fb_return(fb);
        cameraSleep();
        return photo;
    }

    memcpy(photo.data, fb->buf, fb->len);
    photo.size   = fb->len;
    photo.width  = fb->width;
    photo.height = fb->height;

    esp_camera_fb_return(fb);
    cameraSleep();

    Serial.printf("[CAM] Foto acquisita: %dx%d, %u byte JPEG\n",
                  photo.width, photo.height, photo.size);
    return photo;
}

// Libera la memoria della foto catturata
void freePhoto(CapturedPhoto& photo) {
    if (photo.data) {
        free(photo.data);
        photo.data = nullptr;
        photo.size = 0;
    }
}

#endif
