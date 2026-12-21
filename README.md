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

- **v3 – Chimenea, Reyes y juego**: chimenea con fuego, Reyes Magos y juego «Atrapa los regalos» (el juego y los Reyes siguen en el historial, commit v3).
- **v4 – Mensajes desde el móvil**: se quitan los Reyes y el juego. Desde el móvil se envían mensajes al panel con botones de dibujos, colores y dictado por voz.

## Control desde el móvil
El ESP32 crea su propia WiFi **«Panel de Navidad»** (clave `aspe2026`). Al conectarse se abre sola la página (si no, `http://192.168.4.1`).
- Pantallas: 🔁 Todas (bucle con fundidos), 🎄 Árbol, 🎅 Papá Noel, ⛄ Muñeco, 🔥 Chimenea, 🎆 Fuegos, 🖼 Foto. Una pantalla elegida se queda fija hasta volver a «Todas».
- 📷 Foto: se elige del móvil, se encuadra arrastrando y con zoom (pellizco o barra) en la vista previa, se ajusta a 192×64 con corrección de color para LED y se guarda en la flash del ESP32 (sobrevive a apagados). Entra en el bucle como última pantalla.
- 🎬 Vídeo o GIF: se envía en directo, fotograma a fotograma (RGB332, unos 8-12 fps) mientras la página siga abierta.
- Botones con dibujo: TE QUIERO, HOLA PAPA NOEL, FELIZ NAVIDAD, ERES UNA ESTRELLA, QUIERO REGALOS, JA JA JA. Cada uno sale en el panel con su icono animado.
- Mensaje libre: tocar 🎤, hablar con el micrófono del teclado del móvil y pulsar «MOSTRAR EN EL PANEL».
- Emojis: teclado de 22 emojis en la página (corazones de colores, caras, Papá Noel, árbol, estrella, regalo, muñeco, campana, copo, pulgar, fiesta, reno, perro, gato, galleta). En el panel se dibujan en pixel art.
- Colores: arcoíris, rojo, verde, azul, amarillo o blanco.
El mensaje pasa 3 veces (o 15 s si cabe entero) y vuelven las escenas.

![Pases](docs/pases.png)
![Mensajes](docs/mensajes.png)
![Emojis](docs/emojis.png)
![Fuegos](docs/fuegos.png)
