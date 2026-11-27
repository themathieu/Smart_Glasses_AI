@echo off
title Installazione Dipendenze Server Smart Glasses
cd /d "%~dp0"

echo =========================================================
echo    INSTALLAZIONE DIPENDENZE SERVER SMART GLASSES AI
echo =========================================================
echo.

:: 1. Rileva Python
set "PYTHON_EXE="
python --version >nul 2>&1
if "%ERRORLEVEL%"=="0" (
    set "PYTHON_EXE=python"
) else if exist "%LOCALAPPDATA%\Programs\Python\Python311\python.exe" (
    set "PYTHON_EXE=%LOCALAPPDATA%\Programs\Python\Python311\python.exe"
    set "PATH=%LOCALAPPDATA%\Programs\Python\Python311;%LOCALAPPDATA%\Programs\Python\Python311\Scripts;%PATH%"
) else if exist "%LOCALAPPDATA%\Programs\Python\Python312\python.exe" (
    set "PYTHON_EXE=%LOCALAPPDATA%\Programs\Python\Python312\python.exe"
    set "PATH=%LOCALAPPDATA%\Programs\Python\Python312;%LOCALAPPDATA%\Programs\Python\Python312\Scripts;%PATH%"
) else if exist "C:\Program Files\Python311\python.exe" (
    set "PYTHON_EXE=C:\Program Files\Python311\python.exe"
    set "PATH=C:\Program Files\Python311;C:\Program Files\Python311\Scripts;%PATH%"
)

if "%PYTHON_EXE%"=="" (
    echo [ERRORE CRITICO] Python non e' stato trovato!
    echo Assicurati di aver completato l'installazione di Python 3.11.
    pause
    exit /b 1
)

echo [PYTHON] Trovato: %PYTHON_EXE%
"%PYTHON_EXE%" --version
echo.

:: 2. Installa librerie da requirements.txt
echo [1/2] Installazione pacchetti Python (FastAPI, Faster-Whisper, Edge-TTS)...
"%PYTHON_EXE%" -m pip install --upgrade pip
"%PYTHON_EXE%" -m pip install -r requirements.txt
if errorlevel 1 (
    echo.
    echo [ERRORE] Errore durante l'installazione delle librerie pip.
    pause
    exit /b 1
)

:: 3. Download modello Ollama
echo.
echo [2/2] Download modello Qwen2.5-VL-3B su Ollama...
ollama pull qwen2.5vl:3b

echo.
echo =========================================================
echo  INSTALLAZIONE COMPLETATA CON SUCCESSO!
echo  Ora puoi avviare il server aprendo: start_server.bat
echo =========================================================
pause
