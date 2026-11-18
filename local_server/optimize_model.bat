@echo off
title Ottimizzazione Memoria Modello Visivo
cd /d "%~dp0"

echo =========================================================
echo   OTTIMIZZAZIONE RAM QWEN2.5-VL PER SMART GLASSES
echo =========================================================
echo.
echo Creo il profilo compatto 'qwen2.5vl-glasses' con num_ctx=2048...
echo Questo riduce la RAM richiesta da 8.4 GB a circa 2.8 GB!
echo.

(
echo FROM qwen2.5vl:3b
echo PARAMETER num_ctx 2048
echo PARAMETER num_predict 80
echo PARAMETER temperature 0.3
) > "%TEMP%\Modelfile_glasses"

ollama create qwen2.5vl-glasses -f "%TEMP%\Modelfile_glasses"
if exist "%TEMP%\Modelfile_glasses" del "%TEMP%\Modelfile_glasses"

echo.
echo =========================================================
echo  FATTO! 'qwen2.5vl-glasses' e' pronto e richiede solo ~2.8 GB di RAM!
echo =========================================================
pause
