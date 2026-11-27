"""
=============================================================================
  SMART GLASSES AI - SERVER LOCALE PC (Bassa Latenza)
  Hardware target: 16 GB RAM + 4 GB VRAM
  
  Pipeline:
    1. STT: Faster-Whisper (su CPU int8, zero VRAM usata, ~200 ms)
    2. VLM: Ollama con auto-selezione modello (Qwen2.5-VL se presente, altrimenti Qwen2.5 testo)
    3. TTS: Piper TTS offline (~150 ms) oppure Edge-TTS neurale nativo async (~300 ms)
=============================================================================
"""

import os
import io
import time
import base64
import subprocess
import requests
import uvicorn
from fastapi import FastAPI, HTTPException
from pydantic import BaseModel

app = FastAPI(title="Smart Glasses Local Server")

# ===== CONFIGURAZIONE =====
HOST = "0.0.0.0"
PORT = 8000

# 1. Configurazione Ollama
OLLAMA_CHAT_URL = "http://localhost:11434/api/chat"
OLLAMA_GEN_URL  = "http://localhost:11434/api/generate"
OLLAMA_TAGS     = "http://localhost:11434/api/tags"

# 2. Configurazione Piper TTS (Offline)
SCRIPT_DIR  = os.path.dirname(os.path.abspath(__file__))
PIPER_DIR   = os.path.join(SCRIPT_DIR, "piper")
PIPER_EXE   = os.path.join(PIPER_DIR, "piper.exe")
PIPER_MODEL = os.path.join(PIPER_DIR, "it_IT-paola-medium.onnx")

# 3. Caricamento Faster-Whisper
# IMPORTANTE: Carichiamo su CPU (int8) per lasciare TUTTI i 4 GB di VRAM liberi per Ollama!
print("\n" + "="*65, flush=True)
print("       SMART GLASSES AI - AVVIO SERVER LOCALE", flush=True)
print("="*65, flush=True)
print("[STT] Caricamento Faster-Whisper (modello 'base' su CPU int8)...", flush=True)

whisper_model = None
try:
    from faster_whisper import WhisperModel
    whisper_model = WhisperModel("base", device="cpu", compute_type="int8")
    print("[STT] Faster-Whisper pronto su CPU (Zero VRAM occupata)!", flush=True)
except Exception as e:
    print(f"[STT] AVVISO: Impossibile caricare faster-whisper ({e}).", flush=True)

print("="*65 + "\n", flush=True)


class CapturePayload(BaseModel):
    image: str  # Base64 JPEG
    audio: str  # Base64 WAV (16 kHz mono)


def get_available_ollama_models() -> list[str]:
    """Interroga Ollama per ottenere la lista aggiornata dei modelli effettivamente scaricati."""
    try:
        r = requests.get(OLLAMA_TAGS, timeout=2)
        if r.status_code == 200:
            return [m.get("name", "") for m in r.json().get("models", [])]
    except Exception:
        pass
    return []


def ensure_low_memory_model(models: list[str]) -> list[str]:
    """Se presente qwen2.5vl:3b ma manca il profilo a basso consumo, lo crea al volo via API o CLI."""
    if any("qwen2.5vl-glasses" in m for m in models):
        return models
    vl_candidates = [m for m in models if "qwen2.5vl" in m and "glasses" not in m]
    if vl_candidates:
        base_name = vl_candidates[0]
        print(f"[OLLAMA] Ottimizzazione RAM: creo profilo compatto 'qwen2.5vl-glasses' da {base_name} (num_ctx=2048)...", flush=True)
        # Metodo 1: via Ollama API
        try:
            payload = {
                "name": "qwen2.5vl-glasses",
                "modelfile": f"FROM {base_name}\nPARAMETER num_ctx 2048\nPARAMETER num_predict 80\nPARAMETER temperature 0.3",
                "stream": False
            }
            res = requests.post("http://localhost:11434/api/create", json=payload, timeout=60)
            if res.status_code == 200:
                print("[OLLAMA] Profilo compatto 'qwen2.5vl-glasses' creato con successo via API!", flush=True)
                models.insert(0, "qwen2.5vl-glasses:latest")
                return models
        except Exception as e:
            print(f"[OLLAMA] Creazione via API non riuscita ({e}), provo via CLI...", flush=True)

        # Metodo 2: via CLI subprocess
        try:
            import tempfile
            mf_path = os.path.join(tempfile.gettempdir(), "Modelfile_glasses")
            with open(mf_path, "w", encoding="utf-8") as f:
                f.write(f"FROM {base_name}\nPARAMETER num_ctx 2048\nPARAMETER num_predict 80\nPARAMETER temperature 0.3\n")
            res_cli = subprocess.run(["ollama", "create", "qwen2.5vl-glasses", "-f", mf_path], capture_output=True, text=True, timeout=60)
            if res_cli.returncode == 0:
                print("[OLLAMA] Profilo compatto 'qwen2.5vl-glasses' creato con successo via CLI!", flush=True)
                models.insert(0, "qwen2.5vl-glasses:latest")
            if os.path.exists(mf_path):
                os.remove(mf_path)
        except Exception as e2:
            print(f"[OLLAMA] Creazione via CLI non riuscita ({e2})", flush=True)

    return models


def select_best_model(models: list[str]) -> tuple[str, bool]:
    """Seleziona il modello migliore disponibile in Ollama: prima Vision (VLM), poi Text-Only."""
    models = ensure_low_memory_model(models)

    # 1. Cerca prima modelli con visione ottimizzati a basso consumo di memoria
    for v_target in ["qwen2.5vl-glasses", "qwen2.5vl", "qwen3-vl", "moondream", "llava", "minicpm-v"]:
        for m in models:
            if v_target in m:
                return m, True

    # 2. Se non ci sono modelli visivi, cerca modelli solo testo (es. qwen2.5:3b)
    for t_target in ["qwen2.5", "llama3", "mistral", "phi"]:
        for m in models:
            if t_target in m:
                return m, False

    # 3. Fallback sul primo modello presente
    if models:
        return models[0], False

    # Default assoluto
    return "qwen2.5vl-glasses", True


def transcribe_audio_wav(wav_bytes: bytes) -> str:
    """Trascrive l'audio WAV registrato dagli occhiali tramite Faster-Whisper."""
    if not whisper_model:
        return ""

    t0 = time.time()
    wav_io = io.BytesIO(wav_bytes)
    segments, _ = whisper_model.transcribe(wav_io, language="it", beam_size=1)
    text = " ".join([s.text for s in segments]).strip()
    dt = int((time.time() - t0) * 1000)
    print(f"[STT] Audio trascritto in {dt} ms: \"{text}\"", flush=True)
    return text


def query_ollama(user_prompt: str, image_b64: str) -> str:
    """Interroga Ollama con auto-adattamento: usa la visione via /api/chat se disponibile, o solo testo."""
    t0 = time.time()

    models = get_available_ollama_models()
    model_name, has_vision = select_best_model(models)

    if not models:
        print("[OLLAMA] Nessun modello trovato in Ollama!", flush=True)
        return "Nessun modello trovato in Ollama. Assicurati che Ollama sia avviato sul PC."

    clean_img_b64 = "".join(image_b64.split()) if image_b64 else ""
    print(f"[OLLAMA] Modello selezionato: '{model_name}' (Visione: {has_vision} | Dimensione JPEG B64: {len(clean_img_b64)} char)", flush=True)

    system_prompt = (
        "Sei l'assistente AI per gli smart glasses dell'utente. "
        "Rispondi alla domanda dell'utente in italiano in modo sintetico, chiaro e diretto (massimo 1-2 frasi brevi), "
        "senza formattazione markdown né asterischi perché la risposta verrà ascoltata a voce."
    )

    if has_vision and clean_img_b64:
        content_prompt = user_prompt if user_prompt else "Descrivi chiaramente e in brevissimo cosa vedi in questa immagine."
        payload = {
            "model": model_name,
            "messages": [
                {"role": "system", "content": system_prompt},
                {
                    "role": "user",
                    "content": content_prompt,
                    "images": [clean_img_b64]
                }
            ],
            "stream": False,
            "options": {
                "num_ctx": 2048,
                "num_predict": 80,
                "temperature": 0.3
            }
        }
    else:
        if not has_vision:
            print(f"[OLLAMA] NOTA: '{model_name}' e' solo testo. Non analizzo la foto.", flush=True)
        content_prompt = user_prompt if user_prompt else "Saluta brevemente l'utente dicendo che lo ascolti."
        payload = {
            "model": model_name,
            "messages": [
                {"role": "system", "content": system_prompt},
                {"role": "user", "content": content_prompt}
            ],
            "stream": False,
            "options": {
                "num_ctx": 1024,
                "num_predict": 80,
                "temperature": 0.3
            }
        }

    try:
        resp = requests.post(OLLAMA_CHAT_URL, json=payload, timeout=45)
        if resp.status_code == 200:
            data = resp.json()
            ans = data.get("message", {}).get("content", "").strip()
            dt = int((time.time() - t0) * 1000)
            print(f"[VLM] Risposta generata da {model_name} in {dt} ms: \"{ans}\"", flush=True)
            return ans
        else:
            err_msg = resp.text
            print(f"[VLM] Errore Ollama HTTP {resp.status_code}: {err_msg}", flush=True)
            if "system memory" in err_msg.lower() and model_name != "qwen2.5vl-glasses":
                print("[VLM] RAM insufficiente per il modello completo. Provo fallback su modello solo testo...", flush=True)
                for t_model in [m for m in models if "qwen2.5" in m and "vl" not in m]:
                    print(f"[VLM] Fallback su '{t_model}'...", flush=True)
                    t_payload = {
                        "model": t_model,
                        "messages": [
                            {"role": "system", "content": system_prompt},
                            {"role": "user", "content": user_prompt if user_prompt else "Ciao"}
                        ],
                        "stream": False,
                        "options": {"num_ctx": 1024, "num_predict": 80, "temperature": 0.3}
                    }
                    try:
                        fb_resp = requests.post(OLLAMA_CHAT_URL, json=t_payload, timeout=20)
                        if fb_resp.status_code == 200:
                            return fb_resp.json().get("message", {}).get("content", "").strip()
                    except Exception:
                        pass
            return f"Errore dal modello locale: HTTP {resp.status_code}"
    except requests.exceptions.Timeout:
        print("[VLM] Timeout durante la richiesta a Ollama (superati i 45 secondi)", flush=True)
        return "Il modello locale ha impiegato troppo tempo per rispondere."
    except Exception as e:
        print(f"[VLM] Errore connessione Ollama: {e}", flush=True)
        return "Errore di connessione con Ollama sul PC."


def clean_text_for_tts(text: str) -> str:
    """Rimuove markdown, tag think, emoji e simboli che rendono la voce innaturale."""
    import re
    # 1. Rimuovi tag di ragionamento interno
    text = re.sub(r'<think>.*?</think>', '', text, flags=re.DOTALL)
    # 2. Rimuovi formattazione markdown (*, _, #, `, ~)
    text = re.sub(r'[*_#`~]', '', text)
    # 3. Rimuovi link markdown
    text = re.sub(r'\[(.*?)\]\(.*?\)', r'\1', text)
    # 4. Rimuovi elenchi puntati a inizio riga
    text = re.sub(r'^\s*[-•*]\s+', '', text, flags=re.MULTILINE)
    # 5. Rimuovi caratteri speciali insoliti ma mantieni punteggiatura italiana
    text = re.sub(r'[^\w\s.,!?:;\'"àèéìòùÀÈÉÌÒÙáéíóúÁÉÍÓÚ-]', '', text)
    # 6. Collassa spazi
    text = re.sub(r'\s+', ' ', text).strip()
    return text


def process_audio_for_bone_conduction(pcm_bytes: bytes, sample_rate: int = 16000) -> bytes:
    """Ottimizza l'audio per trasduttore osseo: taglia sub-bassi (<250 Hz) e attenua per evitare che gracchi o vibri."""
    if not pcm_bytes:
        return b""
    try:
        import numpy as np
        samples = np.frombuffer(pcm_bytes, dtype=np.int16).astype(np.float32)

        # Filtro passa-alto a 250 Hz: rimuove le frequenze basse che fanno sbattere la bobina mobile del trasduttore
        fc = 250.0
        rc = 1.0 / (2.0 * np.pi * fc)
        dt = 1.0 / sample_rate
        alpha = rc / (rc + dt)

        filtered = np.empty_like(samples)
        filtered[0] = samples[0]
        for i in range(1, len(samples)):
            filtered[i] = alpha * (filtered[i - 1] + samples[i] - samples[i - 1])

        # Scala il volume al 25% (-12 dB): livello ideale per trasduttori a conduzione ossea (MAX98357A eroga 3W)
        # Questo elimina completamente la distorsione ('gracchia') e il tremolio meccanico ('vibra')!
        filtered *= 0.25
        np.clip(filtered, -32767, 32767, out=filtered)
        return filtered.astype(np.int16).tobytes()
    except Exception as e:
        print(f"[TTS] Avviso filtro audio: {e}", flush=True)
        return pcm_bytes


async def synthesize_speech_async(text: str) -> tuple[bytes, int]:
    """Genera audio PCM 16-bit mono a 16000 Hz ottimizzato per conduzione ossea."""
    t0 = time.time()
    target_rate = 16000

    # Opzione A: Piper TTS offline ultraveloce (~150 ms)
    if os.path.exists(PIPER_EXE) and os.path.exists(PIPER_MODEL):
        try:
            cmd = [PIPER_EXE, "--model", PIPER_MODEL, "--output-raw"]
            proc = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
            pcm_data, _ = proc.communicate(input=text.encode("utf-8"))
            if pcm_data:
                # Piper produce 22050 Hz, ricampioniamo a 16000 Hz con PyAV
                import numpy as np
                import av
                audio_arr = np.frombuffer(pcm_data, dtype=np.int16).reshape(1, -1)
                in_frame = av.AudioFrame.from_ndarray(audio_arr, format='s16', layout='mono')
                in_frame.rate = 22050
                res = av.AudioResampler(format='s16', layout='mono', rate=target_rate)
                out_pcm = bytearray()
                for rf in res.resample(in_frame):
                    out_pcm.extend(bytes(rf.planes[0]))
                for rf in res.resample(None):
                    out_pcm.extend(bytes(rf.planes[0]))
                dt = int((time.time() - t0) * 1000)
                filtered_pcm = process_audio_for_bone_conduction(bytes(out_pcm), target_rate)
                print(f"[TTS] Sintesi vocale Piper (16000 Hz) completata in {dt} ms ({len(filtered_pcm)} byte)", flush=True)
                return filtered_pcm, target_rate
        except Exception as e:
            print(f"[TTS] Errore Piper: {e}, provo Edge-TTS...", flush=True)

    # Opzione B: Edge-TTS neurale nativo async (~300 ms, Microsoft Elsa)
    try:
        import edge_tts
        import av

        communicate = edge_tts.Communicate(text, "it-IT-ElsaNeural")
        mp3_bytes = bytearray()
        async for chunk in communicate.stream():
            if chunk["type"] == "audio":
                mp3_bytes.extend(chunk["data"])

        if len(mp3_bytes) == 0:
            print("[TTS] Avviso: Nessun byte ricevuto da Edge-TTS", flush=True)
            return b"", target_rate

        # Converte MP3 in PCM 16-bit mono a 16000 Hz (frequenza nativa I2S dell'ESP32)
        container = av.open(io.BytesIO(mp3_bytes))
        resampler = av.AudioResampler(format='s16', layout='mono', rate=target_rate)
        pcm_bytes = bytearray()
        for frame in container.decode(audio=0):
            resampled_frames = resampler.resample(frame)
            for rf in resampled_frames:
                pcm_bytes.extend(bytes(rf.planes[0]))
        # Svuota buffer residuo del resampler
        for rf in resampler.resample(None):
            pcm_bytes.extend(bytes(rf.planes[0]))

        dt = int((time.time() - t0) * 1000)
        # Filtra i sub-bassi che fanno vibrare meccanicamente il trasduttore osseo
        filtered_pcm = process_audio_for_bone_conduction(bytes(pcm_bytes), target_rate)
        print(f"[TTS] Sintesi Edge-TTS (16000 Hz) completata in {dt} ms ({len(filtered_pcm)} byte PCM)", flush=True)
        return filtered_pcm, target_rate
    except Exception as e:
        print(f"[TTS] Errore sintesi vocale: {e}", flush=True)

    return b"", target_rate


@app.get("/ping")
@app.post("/ping")
def ping():
    models = get_available_ollama_models()
    return {
        "status": "ok",
        "service": "Smart Glasses AI Local Server",
        "models_available": models,
        "whisper_ready": (whisper_model is not None),
        "piper_ready": (os.path.exists(PIPER_EXE) and os.path.exists(PIPER_MODEL))
    }


@app.post("/process")
async def process_interaction(payload: CapturePayload):
    total_start = time.time()
    print("\n" + "-"*55, flush=True)
    print("[REQ] Ricevuta cattura dagli Smart Glasses via LAN HTTP...", flush=True)

    # 1. Decodifica foto JPEG e audio WAV da Base64
    try:
        image_bytes = base64.b64decode(payload.image)
        wav_bytes   = base64.b64decode(payload.audio)
        print(f"[REQ] Dati ricevuti: Foto {len(image_bytes)} B | Audio {len(wav_bytes)} B", flush=True)

        # Salva la foto su disco per verifica visiva immediata
        try:
            with open("last_capture.jpg", "wb") as f:
                f.write(image_bytes)
            print(f"[REQ] Foto salvata per controllo visivo in 'last_capture.jpg' ({len(image_bytes)} byte)", flush=True)
        except Exception:
            pass
    except Exception as e:
        raise HTTPException(status_code=400, detail=f"Errore decodifica Base64: {e}")

    # 2. Trascrizione vocale con Faster-Whisper
    user_query = transcribe_audio_wav(wav_bytes)

    # 3. Risposta del modello su Ollama
    answer_text = query_ollama(user_query, payload.image)

    # 4. Sintesi vocale asincrona (su testo ripulito da markdown/emoji)
    clean_text = clean_text_for_tts(answer_text)
    pcm_audio, sample_rate = await synthesize_speech_async(clean_text)

    # 5. Codifica audio PCM in Base64 per rimandarlo agli occhiali
    audio_b64 = base64.b64encode(pcm_audio).decode("ascii") if pcm_audio else ""

    total_ms = int((time.time() - total_start) * 1000)
    print(f"[TOTALE] Ciclo completo completato in {total_ms} ms!", flush=True)
    print("-" * 55 + "\n", flush=True)

    return {
        "text": answer_text,
        "audio": audio_b64,
        "sample_rate": str(sample_rate)  # Stringa con virgolette: compatibile al 100% con extractJsonStringValue dell'ESP32
    }


def get_local_ip():
    """Rileva l'indirizzo IP locale del PC usato per connettersi agli occhiali."""
    import socket
    try:
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.connect(("8.8.8.8", 80))
        ip = s.getsockname()[0]
        s.close()
        return ip
    except Exception:
        return "127.0.0.1"


if __name__ == "__main__":
    my_ip = get_local_ip()
    print("\n" + "="*65, flush=True)
    print("       SMART GLASSES AI - SERVER ATTIVO E PRONTO!", flush=True)
    print(f"       IP DEL TUO PC:   {my_ip}", flush=True)
    print(f"       PORTA SERVER:    {PORT}", flush=True)
    print("="*65, flush=True)
    print(f"-> Imposta su settings.txt degli occhiali:", flush=True)
    print(f"   LOCAL_SERVER_IP={my_ip}", flush=True)
    print(f"   LOCAL_SERVER_PORT={PORT}", flush=True)
    print("="*65 + "\n", flush=True)

    # Verifica e ottimizzazione modello su Ollama
    init_models = get_available_ollama_models()
    init_models = ensure_low_memory_model(init_models)
    active_m, has_v = select_best_model(init_models)
    print(f"[OLLAMA] Modello attivo predefinito: '{active_m}' (Supporto Visione: {has_v})\n", flush=True)

    uvicorn.run(app, host=HOST, port=PORT, log_level="warning")
