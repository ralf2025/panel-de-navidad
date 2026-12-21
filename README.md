# Panel de Navidad

Escenas navideñas para un panel LED HUB75 de 3×2 módulos P5 64×32 (192×64 píxeles) movido por un ESP32.

## Hardware
- 6 módulos P5 (2121) 64×32, 1/16 scan, montados 3 de ancho × 2 de alto (cadena `CHAIN_TOP_RIGHT_DOWN`, imagen girada 180°).
- ESP32-WROOM-32 (USB CH340, COM5) con los pines por defecto de la librería.
- Alimentación 5 V.

## Software
- Librería «ESP32 HUB75 LED MATRIX PANEL DMA Display» 3.0.11 (mrcodetastic) y «Adafruit GFX Library».
- `instalar_esp32.bat`: instala arduino-cli, el soporte ESP32 y las librerías, y compila.
- `subir_panel.bat`: compila y graba por COM5.

## Versiones
- **v1 – Árbol**: árbol con bolas y estrella, nieve, regalos y «FELIZ NAVIDAD, ASPE!».
- **v2 – Pases**: tres escenas con fundido: árbol, Papá Noel con renos sobre el pueblo nevado, muñeco de nieve con guirnalda y «FELICES FIESTAS».

![Pases](docs/pases.png)
