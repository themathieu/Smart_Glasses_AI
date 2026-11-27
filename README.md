# 👓 Wearable Multimodal AI Smart Glasses (ESP32-S3)

An open-source, modular wearable AI device built on the **ESP32-S3 (N16R8)**.  
The smart glasses capture first-person photos and voice queries simultaneously via capacitive touch interaction and process them through a flexible **Dual-Architecture**:
1. **Standalone Cloud Mode**: Operates fully autonomously over WiFi/Hotspot using the **Google Gemini Multimodal API** (or **OpenAI**) with no host PC required.
2. **High-Speed Local Server Mode**: Streams unencrypted LAN HTTP payloads to a dedicated PC running **Faster-Whisper + Ollama (Qwen2.5-VL) + Piper/Edge-TTS** for local privacy and sub-3-second end-to-end response times.

Audio feedback is delivered privately through an I2S amplifier and a **temporal bone conduction transducer**, keeping the wearer's ears unobstructed.

---

## 🌟 Key Architecture & Capabilities

```
                       ┌─────────────────────────┐
                       │   TTP223 Touch Sensor   │
                       └────────────┬────────────┘
                                    │ Tap
                                    ▼
                       ┌─────────────────────────┐
                       │   ESP32-S3 Controller   │
                       │   DFS: 80MHz ➔ 240MHz   │
                       └──────┬───────────┬──────┘
       1. Capture JPEG (OV2640)│           │ 2. Record 16kHz WAV (INMP441)
                              ▼           ▼
                       ┌─────────────────────────┐
                       │   IAIProvider Factory   │
                       └──────┬───────────┬──────┘
                              │           │
          ┌───────────────────┘           └───────────────────┐
          │ AI_PROVIDER=gemini / openai                       │ AI_PROVIDER=local
          ▼                                                   ▼
┌─────────────────────────────────┐        ┌─────────────────────────────────┐
│     Cloud Multimodal API        │        │      Local PC Server (LAN)      │
│  (Direct HTTPS/TLS via WiFi)    │        │      (FastAPI Plain HTTP)       │
├─────────────────────────────────┤        ├─────────────────────────────────┤
│ • Google Gemini (3.5 / 2.5)     │        │ • Faster-Whisper (CPU int8 STT) │
│ • Multimodal Vision + Audio In  │        │ • Ollama Qwen2.5-VL / Fallback  │
│ • Native Gemini TTS (PCM Audio) │        │ • Piper Offline TTS (~150ms)    │
│ • Automatic Fallback Cascade    │        │ • Edge-TTS Neural Fallback      │
└────────────────┬────────────────┘        └────────────────┬────────────────┘
                 │                                          │
                 └───────────────────┬──────────────────────┘
                                     │ Base64 / Raw PCM 16-bit
                                     ▼
                       ┌─────────────────────────┐
                       │  MAX98357A I2S Class-D  │
                       │ + Bone Transducer Play  │
                       └─────────────┬───────────┘
                                     │
                                     ▼
                       ┌─────────────────────────┐
                       │ MicroSD Storage (SDMMC) │
                       │ Log capture, text, audio│
                       └─────────────┬───────────┘
                                     │
                                     ▼
                       ┌─────────────────────────┐
                       │  Return to 80MHz Standby│
                       │   OV2640 Clock Gated    │
                       └─────────────────────────┘
```

### 1. Dual Multimodal AI Modes
- **Standalone Cloud Mode (`AI_PROVIDER=gemini`, default)**:
  - Direct HTTPS/TLS streaming to Google Gemini API (`generativelanguage.googleapis.com`).
  - Supports multimodal analysis (JPEG snapshot + 16 kHz WAV audio query in a single JSON payload).
  - Built-in **model fallback cascade** (`gemini-3.5-flash` ➔ `AI_FALLBACK_MODEL` / `gemini-2.5-flash` ➔ `gemini-3.5-flash-lite` ➔ `gemini-2.0-flash`) ensuring high availability even under rate limits.
  - Native Gemini Text-to-Speech (`gemini-3.8-flash-tts`, with fallback to `gemini-2.5-flash-preview-tts` / `gemini-3.8-flash-lite-tts`) producing 16-bit PCM audio decoded directly in ESP32-S3 PSRAM.
  - Also supports **OpenAI (`AI_PROVIDER=openai`)** with Whisper STT, GPT Vision, and OpenAI TTS.
- **Local Server Mode (`AI_PROVIDER=local`)**:
  - Ultra-low latency over local Wi-Fi LAN using lightweight plain HTTP POST to FastAPI (`server.py`).
  - **Speech-to-Text**: Faster-Whisper running on CPU (`int8`), leaving 100% of GPU VRAM dedicated to the vision model.
  - **Vision-Language Model**: Ollama hosting Qwen2.5-VL (with automatic low-VRAM profile creation `qwen2.5vl-glasses` and text fallback) configured with `OLLAMA_CONTEXT_LENGTH=2048`.
  - **Text-to-Speech**:
    - **Piper TTS**: 100% offline neural synthesis in ~150 ms using ONNX models (`it_IT-paola-medium.onnx`).
    - **Edge-TTS**: Neural synthesis fallback.

### 2. Edge Thermal & Power Engineering
- **Dynamic Frequency Scaling (DFS)**: Runs at **80 MHz** during standby, bursting to **240 MHz** exclusively during capture, encoding, and playback.
- **Camera Clock Gating**: OV2640 master clock (`XCLK`) is driven to 0 Hz during idle periods (`cameraSleep()`), eliminating sensor standby heat.
- **Wi-Fi Modem-Sleep**: Automatically enters power-saving sleep mode between requests (`setWiFiPowerSave(true)`).
- **Audio Optimization for Bone Conduction**: Fade-in (5 ms) and fade-out (35 ms) ramps prevent click/pop noises on the bone transducer.
- **Zero-Copy Memory Management**: Heavy JSON structures and Base64 buffers reside in 8MB Octal PSRAM (`PsramBufferStream`), leaving internal SRAM unfragmented.

---

## 🛠️ Hardware Specifications & Pinout

| Component | Model / Spec | Interface | ESP32-S3 Pins | Notes |
| :--- | :--- | :--- | :--- | :--- |
| **Microcontroller** | ESP32-S3-WROOM-1 (N16R8) | — | — | 16MB Flash, 8MB Octal PSRAM |
| **Camera** | OV2640 (2 Megapixel DVP) | DVP 8-bit | XCLK: 15, SIOD: 4, SIOC: 5, VSYNC: 6, HREF: 7, PCLK: 13, D0-D7: 11, 9, 8, 10, 12, 18, 17, 16 | Dynamic clock gating on XCLK |
| **Microphone** | INMP441 Omnidirectional | I2S (RX) | SCK: 1, WS: 2, SD: 42 | 16 kHz Mono audio capture |
| **Amplifier** | MAX98357A (Class D 3W) | I2S (TX) | BCLK: 1, LRC: 2, DIN: 41 | GAIN connected to GND, SD floating |
| **Audio Transducer**| Bone Conduction (8Ω 0.5W) | Analog diff. | Connected to MAX98357A OUT+ / OUT- | Placed on the temple bone |
| **Touch Trigger**   | TTP223 Capacitive Switch | Digital Input | OUT: GPIO 21 | Debounced touch control |
| **Mass Storage**   | MicroSD Slot | SD_MMC (1-bit) | CMD: 38, CLK: 39, D0: 40 | 20 MHz bus clock, FAT32 |

> 📌 **Interactive Schematic**: Open [`docs/wiring_diagram.html`](docs/wiring_diagram.html) in your browser for an interactive SVG diagram showing all module interconnects and pin mappings.

---

## 📁 Repository Structure

```text
Smart_GlassesAI/
├── README.md                           # Main documentation & architecture guide
├── .gitignore                          # Git exclusions (credentials, build artifacts, media, logs)
│
├── docs/
│   └── wiring_diagram.html             # Interactive SVG pinout and wiring schematic
│
├── firmware/
│   └── smart_glasses_v1/               # Production firmware (Arduino / ESP-IDF)
│       ├── smart_glasses_v1.ino        # Main state machine and execution loop
│       ├── config.h                    # GPIO pin map, audio parameters, AppConfig struct
│       ├── ai_provider.h               # IAIProvider abstract interface & AIResult struct
│       ├── ai_factory.h                # Factory method for runtime provider switching
│       ├── gemini_provider.h           # Google Gemini Multimodal client (HTTPS/TLS + TTS)
│       ├── openai_provider.h           # OpenAI client (Whisper STT + GPT Vision + TTS)
│       ├── local_provider.h            # Fast LAN HTTP client for local PC server
│       ├── audio_manager.h             # Full-duplex I2S audio driver (INMP441 + MAX98357A)
│       ├── camera_manager.h            # OV2640 driver with clock gating and resolution control
│       ├── sd_manager.h                # SD_MMC 1-bit driver, auto-provisioning & settings parser
│       ├── wifi_manager.h              # WiFi connection manager with Modem-Sleep support
│       └── json_helpers.h              # PSRAM-backed Base64 and zero-copy JSON streaming
│
├── local_server/                       # Dedicated Python inference server for Local Mode
│   ├── server.py                       # FastAPI server (Faster-Whisper, Ollama VLM, Piper/Edge-TTS)
│   ├── requirements.txt                # Python package dependencies
│   ├── setup_server.bat                # One-click dependency and Ollama model setup
│   ├── start_server.bat                # Server startup script with memory allocation limits
│   ├── optimize_model.bat              # Script to build low-RAM Ollama model profile
│   ├── get_piper.py                    # Python utility to fetch Piper binary & Italian voice
│   ├── download_piper.bat              # Batch helper for Piper offline TTS download
│   └── piper/                          # Piper TTS engine & ONNX voice models (it_IT-paola-medium)
│
└── tests_and_benchmarks/               # Isolated hardware subsystem validation sketches
    ├── test_audio_touch/               # Capacitive touch trigger + MAX98357A audio verification
    ├── test_camera_sd/                 # OV2640 capture and SD card storage speed test
    ├── test_check_memory/              # Heap & PSRAM integrity and buffer allocation tests
    ├── test_echo_microphone/           # Real-time microphone-to-speaker echo loopback test
    ├── test_sd_card/                   # SD_MMC 1-bit read/write benchmark
    └── test_touch_only/                # TTP223 capacitive sensitivity and debouncing test
```

---

## ⚙️ Configuration Reference (`settings.txt`)

All system settings are loaded dynamically from `/glasses/config/settings.txt` on the MicroSD card at boot.

> 💡 **Auto-Provisioning**: There is **no need to manually create folders or configuration files**. On the first boot with a FAT32-formatted MicroSD, the firmware automatically creates the entire directory structure (`/glasses/captures`, `/glasses/responses`, `/glasses/config`, `/glasses/logs`) and generates a ready-to-use template `settings.txt`. You only need to open the generated file on your PC and enter your credentials.

```ini
# ========================================================
# Smart Glasses AI - Configuration File
# Location: /glasses/config/settings.txt (MicroSD)
# ========================================================

# Wi-Fi Credentials
WIFI_SSID=YourWiFiOrHotspotName
WIFI_PASS=YourWiFiPassword

# AI Provider Selection: "gemini", "local", or "openai"
AI_PROVIDER=gemini

# --------------------------------------------------------
# Cloud Mode Configuration (for AI_PROVIDER=gemini / openai)
# --------------------------------------------------------
AI_API_KEY=AIzaSyYourGeminiApiKeyHere
AI_MODEL=gemini-3.5-flash
AI_FALLBACK_MODEL=gemini-2.5-flash
AI_TTS_MODEL=gemini-3.8-flash-tts
AI_VOICE=Kore
AI_LANGUAGE=it

# --------------------------------------------------------
# Local Server Configuration (for AI_PROVIDER=local)
# --------------------------------------------------------
LOCAL_SERVER_IP=192.168.1.50
LOCAL_SERVER_PORT=8000

# --------------------------------------------------------
# Camera OV2640 Settings
# Resolutions: "HD" (1280x720), "UXGA" (1600x1200), "SXGA", "SVGA", "VGA"
# Quality: 6-12 (lower values = higher JPEG quality)
# --------------------------------------------------------
CAM_RESOLUTION=HD
CAM_QUALITY=8
CAM_HMIRROR=1
CAM_VFLIP=0
```

---

## 🚀 Quick Start Guide

### Mode A: Standalone Cloud Setup (Google Gemini)
*No computer required once flashed. Ideal for outdoor use with a smartphone hotspot.*

1. **Flash Firmware**:
   - Open `firmware/smart_glasses_v1/smart_glasses_v1.ino` in Arduino IDE.
   - Select Board: **ESP32S3 Dev Module**.
   - Tools Settings:
     - **PSRAM**: `OPI PSRAM` (Crucial: enables the 8MB Octal RAM).
     - **Flash Size**: `16MB (128Mb)`.
     - **Partition Scheme**: `16M Flash (3MB APP/9.9MB FATFS)` or default.
     - **Upload Speed**: `921600`.
   - Compile and upload to the ESP32-S3.

2. **First Boot & Automatic MicroSD Provisioning**:
   - Format any MicroSD card as **FAT32** and insert it into the glasses slot.
   - Power on the glasses: the firmware automatically creates all required folders (`/glasses/captures`, `/glasses/responses`, `/glasses/config`, `/glasses/logs`) and generates the template `settings.txt`.
   - Power off, insert the card into your PC/reader, and open `/glasses/config/settings.txt`:
     - Enter your `WIFI_SSID` and `WIFI_PASS`.
     - Enter your `AI_API_KEY` (obtained from [Google AI Studio](https://aistudio.google.com/)).
     - Ensure `AI_PROVIDER=gemini`.

3. **Wear & Run**:
   - Reinsert the MicroSD into the smart glasses and power them on.
   - Tap the capacitive touch sensor on the temple to trigger capture and start speaking, then tap again to stop recording.
   - The device streams to Gemini via TLS and plays the spoken answer via bone conduction.

---

### Mode B: Local PC Server Setup (Zero-Cloud / Sub-3s Latency)
*Best for home/lab environments, total privacy, or low-latency experiments.*

1. **Prerequisites**:
   - Windows PC with Python 3.11+ and an NVIDIA GPU (recommended, minimum 4GB VRAM).
   - Install [Ollama](https://ollama.com/) and pull the vision model:
     ```bash
     ollama pull qwen2.5vl:3b
     ```
2. **Install Local Server**:
   ```cmd
   cd local_server
   setup_server.bat
   ```
   *(Installs required Python packages from `requirements.txt` and pulls the Ollama model; run `download_piper.bat` if you also want the offline Piper TTS binary).*
3. **Launch Server**:
   ```cmd
   start_server.bat
   ```
   The script auto-detects your local network IP and limits Ollama context memory (`OLLAMA_CONTEXT_LENGTH=2048`) to ensure smooth execution on systems with limited VRAM.
4. **Configure Glasses**:
   - In `/glasses/config/settings.txt` on the MicroSD card, set:
     ```ini
     AI_PROVIDER=local
     LOCAL_SERVER_IP=<Your_PC_IP_Address>
     LOCAL_SERVER_PORT=8000
     ```

---

## 🔬 Subsystem Testing & Diagnostics

The `tests_and_benchmarks/` directory contains standalone Arduino sketches to test each hardware subsystem before assembling the full system:

| Sketch | Target Subsystem | Diagnostic Objective |
| :--- | :--- | :--- |
| **`test_touch_only`** | TTP223 Sensor | Validates touch sensor debounce, sensitivity, and interrupt firing. |
| **`test_audio_touch`** | TTP223 + MAX98357A | Tests touch-to-play latency and bone transducer frequency response with test waveforms. |
| **`test_echo_microphone`**| INMP441 + MAX98357A | Real-time audio loopback: verifies microphone clarity and I2S full-duplex clock synchronization. |
| **`test_camera_sd`** | OV2640 + MicroSD | Captures consecutive JPEG images and benchmarks SDMMC write speeds. |
| **`test_sd_card`** | MicroSD Slot | Tests 1-bit SDMMC bus speeds and checks folder creation reliability. |
| **`test_check_memory`** | ESP32-S3 Memory | Verifies that the full 8MB Octal PSRAM is detected and allocates multi-megabyte buffers. |

---

## 🛡️ License & Acknowledgments

This project is open-source under the **MIT License**.  
Developed by **Matteo Dossi** (2026).

Special thanks to the open-source projects making edge AI possible:
- [Ollama](https://ollama.com/) & [Qwen2.5-VL](https://github.com/QwenLM/Qwen2.5-VL)
- [Faster-Whisper](https://github.com/SYSTRAN/faster-whisper)
- [Piper TTS](https://github.com/rhasspy/piper)
- [Espressif ESP32 Arduino Core](https://github.com/espressif/arduino-esp32)
