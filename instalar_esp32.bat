@echo off
chcp 65001 >nul
set "URL=https://espressif.github.io/arduino-esp32/package_esp32_index.json"
set "SKETCH=%~dp0panel_navidad"

echo === 1/5 Instalando arduino-cli ===
winget install --id ArduinoSA.CLI -e --accept-source-agreements --accept-package-agreements

set "ACLI=%ProgramFiles%\Arduino CLI\arduino-cli.exe"
if not exist "%ACLI%" for /f "delims=" %%i in ('where arduino-cli 2^>nul') do set "ACLI=%%i"
if not exist "%ACLI%" (
  echo No encuentro arduino-cli. Cierra esta ventana y vuelve a ejecutar el script.
  pause
  exit /b 1
)

echo === 2/5 Instalando soporte ESP32 ===
"%ACLI%" core update-index --additional-urls %URL%
"%ACLI%" core install esp32:esp32 --additional-urls %URL%

echo === 3/5 Instalando librerias ===
"%ACLI%" lib update-index
"%ACLI%" lib install "ESP32 HUB75 LED MATRIX PANEL DMA Display@3.0.11"
"%ACLI%" lib install "Adafruit GFX Library"

echo === 4/5 Compilando el programa navideno ===
"%ACLI%" compile --fqbn esp32:esp32:esp32 "%SKETCH%"
if errorlevel 1 (
  echo Fallo con el soporte ESP32 3.x. Probando con la version 2.0.17...
  "%ACLI%" core install esp32:esp32@2.0.17 --additional-urls %URL%
  "%ACLI%" compile --fqbn esp32:esp32:esp32 "%SKETCH%"
)

echo === 5/5 Instalando Claude Code ===
powershell -NoProfile -ExecutionPolicy Bypass -Command "irm https://claude.ai/install.ps1 | iex"

echo.
echo Terminado. Revisa arriba que la compilacion no diera errores.
echo Para grabar el panel, ejecuta subir_panel.bat (cuando la copia de seguridad haya terminado).
pause
