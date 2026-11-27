@echo off
title Smart Glasses AI - Local Server
cd /d "%~dp0"

echo =========================================================
echo       SMART GLASSES AI - AVVIO SERVER LOCALE
echo =========================================================
echo.

:: 1. Rilevamento Python
set "PYTHON_EXE="
if exist "%LOCALAPPDATA%\Programs\Python\Python311\python.exe" (
    set "PYTHON_EXE=%LOCALAPPDATA%\Programs\Python\Python311\python.exe"
    set "PATH=%LOCALAPPDATA%\Programs\Python\Python311;%LOCALAPPDATA%\Programs\Python\Python311\Scripts;%PATH%"
    goto :python_found
)
if exist "%LOCALAPPDATA%\Programs\Python\Python312\python.exe" (
    set "PYTHON_EXE=%LOCALAPPDATA%\Programs\Python\Python312\python.exe"
    set "PATH=%LOCALAPPDATA%\Programs\Python\Python312;%LOCALAPPDATA%\Programs\Python\Python312\Scripts;%PATH%"
    goto :python_found
)
if exist "C:\Program Files\Python311\python.exe" (
    set "PYTHON_EXE=C:\Program Files\Python311\python.exe"
    set "PATH=C:\Program Files\Python311;C:\Program Files\Python311\Scripts;%PATH%"
    goto :python_found
)

python --version >nul 2>&1
if "%ERRORLEVEL%"=="0" (
    set "PYTHON_EXE=python"
    goto :python_found
)

echo [ERRORE CRITICO] Python non e' stato trovato sul computer!
echo Assicurati di aver completato l'installazione di Python 3.11.
pause
exit /b 1

:python_found
echo [PYTHON] Utilizzo: "%PYTHON_EXE%"
"%PYTHON_EXE%" --version
echo.

:: 2. Rilevamento e Configurazione Ollama (limite memoria RAM)
echo [1/2] Configurazione Ollama con limite memoria (OLLAMA_CONTEXT_LENGTH=2048)...
set "OLLAMA_CONTEXT_LENGTH=2048"

:: Riavvia Ollama se già attivo, per essere certi che prenda il limite di 2048 token
:: ed evitare il blocco di memoria da 8.4 GB
ollama list >nul 2>&1
if "%ERRORLEVEL%"=="0" (
    echo [OLLAMA] Riavvio del servizio Ollama per applicare il limite di RAM...
    taskkill /F /IM ollama.exe >nul 2>&1
    taskkill /F /IM "ollama app.exe" >nul 2>&1
    ping 127.0.0.1 -n 2 >nul
)

echo [OLLAMA] Avvio servizio Ollama in background...
start "" ollama serve
ping 127.0.0.1 -n 4 >nul

:ollama_running
echo [OLLAMA] Ollama e' attivo e configurato (contesto limitato a 2048 token).
echo.

:: 3. Verifica Modelli Ollama
echo [OLLAMA] Controllo modelli installati...

ollama list | findstr /i "qwen2.5vl-glasses" >nul 2>&1
if "%ERRORLEVEL%"=="0" goto :glasses_ready

ollama list | findstr /i "qwen2.5vl" >nul 2>&1
if "%ERRORLEVEL%"=="0" goto :create_glasses

echo [OLLAMA] Modello visivo base qwen2.5vl:3b non trovato.
echo [OLLAMA] Download in corso, attendere...
ollama pull qwen2.5vl:3b

:create_glasses
echo.
echo [OLLAMA] Ottimizzazione RAM: creo 'qwen2.5vl-glasses' (num_ctx=2048)...
echo [OLLAMA] Riduzione memoria da 8.4 GB a ~2.8 GB in corso...
(
echo FROM qwen2.5vl:3b
echo PARAMETER num_ctx 2048
echo PARAMETER num_predict 80
echo PARAMETER temperature 0.3
) > "%TEMP%\Modelfile_glasses"
ollama create qwen2.5vl-glasses -f "%TEMP%\Modelfile_glasses"
if exist "%TEMP%\Modelfile_glasses" del "%TEMP%\Modelfile_glasses"

:glasses_ready
echo [OLLAMA] Modello 'qwen2.5vl-glasses' pronto! (RAM ottimizzata ~2.8 GB)
echo.

:: 4. Avvio Server Python
echo [2/2] Avvio server Smart Glasses su http://0.0.0.0:8000...
echo.
"%PYTHON_EXE%" -u server.py

echo.
echo [AVVISO] Il server Python e' terminato.
pause
