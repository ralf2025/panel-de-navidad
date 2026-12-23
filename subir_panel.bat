@echo off
set "PUERTO=COM6"
set "ACLI=%ProgramFiles%\Arduino CLI\arduino-cli.exe"
if not exist "%ACLI%" for /f "delims=" %%i in ('where arduino-cli 2^>nul') do set "ACLI=%%i"
echo Grabando el programa navideno en el ESP32 por %PUERTO%...
echo (Si se queda en "Connecting...", manten pulsado BOOT en la placa)
"%ACLI%" compile --upload -p %PUERTO% --fqbn esp32:esp32:esp32 "%~dp0panel_navidad"
pause
