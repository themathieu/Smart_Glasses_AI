@echo off
title Download Piper TTS Offline (Italiano)
cd /d "%~dp0"

echo =========================================================
echo       DOWNLOAD PIPER TTS OFFLINE (Voce Italiana)
echo =========================================================
echo.

if not exist "piper" mkdir piper
cd piper

if exist "piper.exe" (
    echo [PIPER] piper.exe e' gia' presente.
) else (
    echo [PIPER] Scarico archivio Piper per Windows...
    curl -L -o piper.zip "https://github.com/rhasspy/piper/releases/download/v1.2.0/piper_windows_amd64.zip"
    echo [PIPER] Estrazione archivio...
    tar -xf piper.zip
    if exist "piper\piper.exe" (
        copy /y "piper\*" . >nul
        rd /s /q piper
    )
    if exist "piper.zip" del piper.zip
)

if exist "it_IT-paola-medium.onnx" (
    echo [VOCE] Modello vocale italiano paola gia' presente.
) else (
    echo [VOCE] Scarico modello vocale 'it_IT-paola-medium'...
    curl -L -o it_IT-paola-medium.onnx "https://huggingface.co/rhasspy/piper-voices/resolve/v1.0.0/it/it_IT/paola/medium/it_IT-paola-medium.onnx"
    curl -L -o it_IT-paola-medium.onnx.json "https://huggingface.co/rhasspy/piper-voices/resolve/v1.0.0/it/it_IT/paola/medium/it_IT-paola-medium.onnx.json"
)

echo.
echo =========================================================
echo  PIPER TTS PRONTO! Sintesi 100%% offline attiva!
echo =========================================================
pause
