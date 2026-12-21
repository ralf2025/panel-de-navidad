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

- **v3 – Chimenea, Reyes y juego**: chimenea con fuego animado y calcetines «A-S-P-E», los Reyes Magos en camello siguiendo la estrella, y el juego «Atrapa los regalos» que se controla desde el móvil.

## El juego
El ESP32 crea su propia WiFi **«Panel de Navidad»** (clave `aspe2026`). Al conectarse con el móvil se abre sola la página del mando (si no, entrar en `http://192.168.4.1`). Se pulsa JUGAR y se mueve el trineo con las flechas: los regalos dan 1 punto, la estrella dorada 5, el carbón quita una vida y dejar caer un regalo también. El récord se guarda en el ESP32. Si nadie juega en un minuto, vuelven las escenas.

![Pases](docs/pases.png)
![Nuevos](docs/nuevos.png)
