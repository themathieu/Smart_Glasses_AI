import os
import urllib.request
import zipfile

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
PIPER_DIR = os.path.join(SCRIPT_DIR, "piper")
os.makedirs(PIPER_DIR, exist_ok=True)

PIPER_ZIP = os.path.join(PIPER_DIR, "piper.zip")
ZIP_URL = "https://github.com/rhasspy/piper/releases/download/v1.2.0/piper_windows_amd64.zip"
VOICE_URL = "https://huggingface.co/rhasspy/piper-voices/resolve/v1.0.0/it/it_IT/paola/medium/it_IT-paola-medium.onnx"
JSON_URL = "https://huggingface.co/rhasspy/piper-voices/resolve/v1.0.0/it/it_IT/paola/medium/it_IT-paola-medium.onnx.json"

print("="*60)
print("       DOWNLOAD PIPER TTS OFFLINE (Windows x64)")
print("="*60)

exe_path = os.path.join(PIPER_DIR, "piper.exe")
if os.path.exists(exe_path):
    print("[PIPER] piper.exe e' gia' presente!")
else:
    print(f"[PIPER] Download piper_windows_amd64.zip...")
    urllib.request.urlretrieve(ZIP_URL, PIPER_ZIP)
    print("[PIPER] Estrazione file in corso...")
    with zipfile.ZipFile(PIPER_ZIP, "r") as z:
        for member in z.infolist():
            filename = os.path.basename(member.filename)
            if not filename:
                continue
            target_path = os.path.join(PIPER_DIR, filename)
            with z.open(member) as src, open(target_path, "wb") as dst:
                dst.write(src.read())
    if os.path.exists(PIPER_ZIP):
        os.remove(PIPER_ZIP)
    print(f"[PIPER] piper.exe estratto con successo in: {PIPER_DIR}")

model_path = os.path.join(PIPER_DIR, "it_IT-paola-medium.onnx")
if os.path.exists(model_path):
    print("[VOCE] Modello italiano paola gia' presente!")
else:
    print("[VOCE] Download modello it_IT-paola-medium.onnx (~63 MB)...")
    urllib.request.urlretrieve(VOICE_URL, model_path)
    urllib.request.urlretrieve(JSON_URL, model_path + ".json")
    print("[VOCE] Modello vocale pronto!")

print("\n[SUCCESSO] Piper TTS e' pronto per la sintesi 100% offline in 150 ms!")
