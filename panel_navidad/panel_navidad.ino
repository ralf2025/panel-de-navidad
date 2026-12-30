// Escena navideña para 9 paneles HUB75 P5 64x32 (montaje 3x3 = 192x96) con ESP32
// Librerías (Arduino IDE > Gestor de librerías):
//   - "ESP32 HUB75 LED MATRIX PANEL DMA Display" (mrcodetastic), versión 3.0.11
//   - "Adafruit GFX Library"
// Pines: los de por defecto de la librería (R1=25 G1=26 B1=27 R2=14 G2=12 B2=13
//        A=23 B=19 C=5 D=17 LAT=4 OE=15 CLK=16), que coinciden con tu cableado.

#include <ESP32-HUB75-MatrixPanel-I2S-DMA.h>
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <LittleFS.h>
#include <esp_task_wdt.h>

// ---------- AJUSTES DEL PANEL ----------
#define PANEL_RES_X 64      // ancho de cada módulo (P5 64x32)
#define PANEL_RES_Y 32      // alto de cada módulo
#define PIN_E       18      // línea E (solo la usan paneles de 64 de alto)
#define FILAS       3       // módulos en vertical
#define COLUMNAS    3       // módulos en horizontal
#define ROTAR_180   false   // true si todo el montaje está boca abajo
#define PROFUNDIDAD_COLOR 6 // bits por color (8 = máximo); 6 ahorra memoria con 9 paneles
#define BRILLO      40      // brillo inicial 0-255 (se cambia desde el móvil)
#define BRILLO_MAX  128     // tope del brillo: más alto, la fuente se queda corta y solo luce el rojo. Bajo = menos consumo
// Ajustes de señal: si salen filas apagadas o píxeles movidos, prueba otros valores (uno cada vez)
#define MODO_PRUEBA  false  // true = números 1-9 en cada panel para comprobar el orden; false = escenas normales
#define LAT_BLANKING 4      // 1-4: más alto = filas más limpias (quita líneas oscuras y fantasmas)
#define CLK_FASE     true   // prueba false si ves píxeles desplazados o columnas raras
#define VELOCIDAD_RELOJ HUB75_I2S_CFG::HZ_8M    // 8 MHz: la más lenta y segura

const char *MENSAJE = "FELIZ NAVIDAD, ASPE!  ";
const char *NOMBRE  = "ASPE";

// WiFi propia del panel para enviar mensajes desde el móvil
const char *WIFI_NOMBRE = "Panel de Navidad";
const char *WIFI_CLAVE  = "aspe2026";        // mínimo 8 caracteres
// ---------------------------------------

#define PANEL_CHAIN (FILAS * COLUMNAS)

// Orden de la cadena, mirando el montaje de frente: número de cada panel en la cadena
// (1 = el último, 9 = el conectado al ESP32), y filas montadas boca abajo.
const uint8_t MAPA[FILAS][COLUMNAS] = { { 1, 2, 3 },
                                        { 6, 5, 4 },
                                        { 7, 8, 9 } };
const bool FILA_GIRADA[FILAS] = { false, true, false };

// Tipos usados como parámetros de funciones (deben ir aquí arriba por el preprocesador de Arduino)
struct Cohete { float x, y, vy, objetivo; uint8_t tipo; bool activo; };

const int W = PANEL_RES_X * COLUMNAS;     // 192
const int H_TOTAL = PANEL_RES_Y * FILAS;  // 96
const int BANNER_H = PANEL_RES_Y;         // fila de arriba: cartel con nieve y texto
const int H = H_TOTAL - BANNER_H;         // 64: zona de las escenas (filas 2 y 3)
const bool ESTRECHO = W < 160;

MatrixPanel_I2S_DMA *dma_display = nullptr;
GFXcanvas16         *lienzo = nullptr;    // escenas (192x64)
GFXcanvas16         *cartel = nullptr;    // cartel de arriba (192x32)

struct Copo { float x, y, vel; uint8_t luz; };
const int N_COPOS = 80;
Copo copos[N_COPOS];

struct Bola { int16_t x, y; uint8_t color; };
const int MAX_BOLAS = 24;
Bola bolas[MAX_BOLAS];
int nBolas = 0;

int16_t scrollX;
uint32_t frame = 0;

uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
  return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}

uint16_t arcoiris(uint8_t pos) {
  pos = 255 - pos;
  if (pos < 85)  return rgb(255 - pos * 3, 0, pos * 3);
  if (pos < 170) { pos -= 85; return rgb(0, pos * 3, 255 - pos * 3); }
  pos -= 170;    return rgb(pos * 3, 255 - pos * 3, 0);
}

const uint16_t PALETA[] = { rgb(255,0,0), rgb(255,200,0), rgb(0,120,255),
                            rgb(255,0,200), rgb(255,255,255) };

// Zona del árbol: un cuadrado de H x H a la izquierda
int arbolAncho() { return H; }

bool dentroArbol(int x, int y, int cx, int top, int h) {
  // Comprueba si un punto cae dentro de alguna de las tres capas
  int capas[3][3] = {
    { top + h * 10 / 100, top + h * 45 / 100, h * 25 / 100 },
    { top + h * 28 / 100, top + h * 70 / 100, h * 35 / 100 },
    { top + h * 48 / 100, top + h * 90 / 100, h * 45 / 100 }
  };
  for (int i = 0; i < 3; i++) {
    int yt = capas[i][0], yb = capas[i][1], hw = capas[i][2];
    if (y < yt || y > yb) continue;
    int medio = hw * (y - yt) / max(1, yb - yt);
    if (abs(x - cx) <= medio - 1) return true;
  }
  return false;
}

void prepararBolas() {
  int cx = arbolAncho() / 2, top = 0, h = H;
  nBolas = 0;
  int intentos = 0;
  int objetivo = min(MAX_BOLAS, max(6, H / 3));
  while (nBolas < objetivo && intentos < 2000) {
    intentos++;
    int x = random(cx - h / 2, cx + h / 2);
    int y = random(top + h / 4, top + h * 88 / 100);
    if (!dentroArbol(x, y, cx, top, h)) continue;
    bool cerca = false;
    for (int i = 0; i < nBolas; i++)
      if (abs(bolas[i].x - x) < 4 && abs(bolas[i].y - y) < 4) cerca = true;
    if (cerca) continue;
    bolas[nBolas++] = { (int16_t)x, (int16_t)y, (uint8_t)random(5) };
  }
}

void dibujarArbol() {
  int cx = arbolAncho() / 2, top = 0, h = H;
  uint16_t verde1 = rgb(0, 110, 20), verde2 = rgb(0, 150, 40), verde3 = rgb(0, 90, 15);

  lienzo->fillTriangle(cx, top + h * 10 / 100, cx - h * 25 / 100, top + h * 45 / 100,
                       cx + h * 25 / 100, top + h * 45 / 100, verde2);
  lienzo->fillTriangle(cx, top + h * 28 / 100, cx - h * 35 / 100, top + h * 70 / 100,
                       cx + h * 35 / 100, top + h * 70 / 100, verde1);
  lienzo->fillTriangle(cx, top + h * 48 / 100, cx - h * 45 / 100, top + h * 90 / 100,
                       cx + h * 45 / 100, top + h * 90 / 100, verde3);

  int troncoW = max(2, h / 10);
  lienzo->fillRect(cx - troncoW / 2, top + h * 90 / 100, troncoW, h - h * 90 / 100, rgb(110, 60, 20));

  // Bolas que parpadean y cambian de color
  for (int i = 0; i < nBolas; i++) {
    uint8_t c = (bolas[i].color + frame / 20) % 5;
    bool encendida = ((frame / 10) + i) % 4 != 0;
    if (encendida) {
      if (H >= 64) lienzo->fillCircle(bolas[i].x, bolas[i].y, 1, PALETA[c]);
      else         lienzo->drawPixel(bolas[i].x, bolas[i].y, PALETA[c]);
    }
  }

  // Estrella que brilla
  int sy = top + h * 10 / 100;
  uint16_t estrella = (frame / 8) % 2 ? rgb(255, 220, 0) : rgb(255, 255, 180);
  int r = max(1, h / 24);
  lienzo->drawFastHLine(cx - r - 1, sy, 2 * r + 3, estrella);
  lienzo->drawFastVLine(cx, sy - r - 1, 2 * r + 3, estrella);
  lienzo->drawLine(cx - r, sy - r, cx + r, sy + r, estrella);
  lienzo->drawLine(cx - r, sy + r, cx + r, sy - r, estrella);
}

void dibujarRegalos() {
  if (H < 64) return;
  int base = H - 2;
  int x0 = arbolAncho() - 6;
  lienzo->fillRect(x0, base - 10, 12, 10, rgb(200, 0, 0));
  lienzo->drawFastVLine(x0 + 6, base - 10, 10, rgb(255, 215, 0));
  lienzo->drawFastHLine(x0, base - 6, 12, rgb(255, 215, 0));
  lienzo->fillRect(x0 + 14, base - 7, 9, 7, rgb(0, 80, 200));
  lienzo->drawFastVLine(x0 + 18, base - 7, 7, rgb(255, 255, 255));
}

void dibujarTexto() {
  lienzo->setTextWrap(false);
  lienzo->setTextSize(2);                       // 12 x 16 px por letra
  int yTexto = (H >= 64) ? 6 : (H - 16) / 2;
  int x = scrollX;
  for (const char *p = MENSAJE; *p; p++) {
    lienzo->setTextColor(arcoiris((uint8_t)(x * 2 + frame * 3)));
    lienzo->setCursor(x, yTexto);
    lienzo->print(*p);
    x += 12;
  }

  if (H >= 64) {
    // Nombre grande, centrado a la derecha del árbol, con colores y un pequeño bote
    int zona0 = arbolAncho() + (ESTRECHO ? 4 : 20);
    int tam = (W - zona0 - 4 >= (int)strlen(NOMBRE) * 18) ? 3 : 2;   // 18x24 o 12x16 px por letra
    int ancho = strlen(NOMBRE) * 6 * tam;
    int cx = zona0 + (W - zona0 - ancho) / 2;
    int bote = (int)(3 * sin(frame * 0.12));
    int y = H - 24 - 6 + bote;
    lienzo->setTextSize(tam);
    int x2 = cx;
    for (const char *p = NOMBRE; *p; p++) {
      lienzo->setTextColor(arcoiris((uint8_t)(frame * 4 + (p - NOMBRE) * 50)));
      lienzo->setCursor(x2, y);
      lienzo->print(*p);
      x2 += 6 * tam;
    }
  }
}

void moverNieve() {
  for (int i = 0; i < N_COPOS; i++) {
    Copo &c = copos[i];
    c.y += c.vel;
    c.x += sin((frame + i * 13) * 0.05) * 0.3;
    if (c.y >= H - 2 || c.x < 0 || c.x >= W) {
      c.x = random(W);
      c.y = -random(1, 10);
      c.vel = random(15, 70) / 100.0;
      c.luz = random(120, 255);
    }
    if (c.y >= 0) lienzo->drawPixel((int)c.x, (int)c.y, rgb(c.luz, c.luz, c.luz));
  }
  lienzo->fillRect(0, H - 2, W, 2, rgb(170, 170, 190));   // suelo nevado
}


// ================== SPRITES ==================
const char *SANTA[] = {
"..........rrrw...........",
".........rrrr............",
"........wwwwww...........",
"........sskss............",
"...nn...wwwwww...........",
"..nnnn.rrwwwwrr..........",
"..nnnn.rrrkkrrr.........y",
"yyyyyyyyyyyyyyyyyyyyyy.y.",
"RRRRRRRRRRRRRRRRRRRRRRy..",
"RRRRRRRRRRRRRRRRRRRRRy...",
".RRRRRRRRRRRRRRRRRRRy....",
"..g......g......g...g....",
"gggggggggggggggggggggg..g",
".ggggggggggggggggggggggg.",
};
const char *RENO_A[] = {
"...........d..d.",
"...........dddd.",
"............bb..",
"...........bkbbN",
"...........bbb..",
".bbbbbbbbbbbb...",
"bbbbbbbbbbbbb...",
".bbbbbbbbbbb....",
".b..b....b..b...",
".b..b....b..b...",
};
const char *RENO_B[] = {
"...........d..d.",
"...........dddd.",
"............bb..",
"...........bkbbN",
"...........bbb..",
".bbbbbbbbbbbb...",
"bbbbbbbbbbbbb...",
".bbbbbbbbbbb....",
"b....b..b....b..",
"b.....b.b.....b.",
};

uint16_t colorSprite(char c) {
  switch (c) {
    case 'r': return rgb(220, 0, 0);
    case 'R': return rgb(150, 0, 0);
    case 'w': return rgb(255, 255, 255);
    case 's': return rgb(255, 180, 130);
    case 'k': return rgb(0, 0, 0);
    case 'y': return rgb(255, 190, 0);
    case 'g': return rgb(150, 150, 160);
    case 'n': return rgb(140, 90, 40);
    case 'b': return rgb(130, 70, 20);
    case 'd': return rgb(90, 50, 10);
    case 'N': return (frame / 6) % 2 ? rgb(255, 0, 0) : rgb(110, 0, 0);   // nariz de Rudolph
  }
  return 0;
}

void dibujarSprite(const char *const *filas, int nFilas, int x, int y) {
  for (int j = 0; j < nFilas; j++)
    for (int i = 0; filas[j][i]; i++)
      if (filas[j][i] != '.') lienzo->drawPixel(x + i, y + j, colorSprite(filas[j][i]));
}

// ================== ESCENA 2: PAPÁ NOEL ==================
struct Estrella { int16_t x, y; float fase; };
const int N_ESTRELLAS = 40;
Estrella estrellas[N_ESTRELLAS];

struct Humo { float x, y; uint8_t vida; };
const int N_HUMO = 18;
Humo humo[N_HUMO];
const int CHIMENEAS[][2] = { {27, 0}, {75, 0}, {143, 0} };   // x de cada chimenea (y se calcula)

const uint16_t CIELO = 0x0003;     // azul noche muy oscuro

// Pueblo: {x, ancho, alto} de cada casa y {x, alto} de cada pino (se ajusta al ancho del panel en setup)
int CASAS[3][3] = { {8, 26, 14}, {62, 20, 11}, {120, 30, 16} };
int PINOS[3][2] = { {48, 20}, {100, 16}, {166, 22} };

void dibujarCasa(int x, int w, int h, uint16_t pared) {
  int y0 = H - 3, top = y0 - h;
  lienzo->fillRect(x, top, w, h, pared);
  lienzo->fillTriangle(x - 2, top, x + w + 1, top, x + w / 2, top - w / 2, rgb(110, 20, 20));
  lienzo->drawLine(x - 2, top, x + w / 2, top - w / 2, rgb(230, 230, 240));     // nieve en el tejado
  lienzo->drawLine(x + w / 2, top - w / 2, x + w + 1, top, rgb(230, 230, 240));
  lienzo->fillRect(x + w - 7, top - w / 2 + 2, 3, w / 2 - 3, rgb(90, 40, 30));  // chimenea
  uint8_t parpadeo = 190 + random(0, 50);
  uint16_t luz = rgb(255, parpadeo, 40);
  lienzo->fillRect(x + 3, top + 3, 4, 4, luz);
  lienzo->fillRect(x + w - 7, top + 3, 4, 4, luz);
  lienzo->fillRect(x + w / 2 - 2, y0 - 6, 4, 6, rgb(80, 40, 10));
}

void dibujarPino(int cx, int h) {
  int y0 = H - 3;
  lienzo->fillTriangle(cx, y0 - h, cx - h / 3, y0 - h / 2, cx + h / 3, y0 - h / 2, rgb(0, 110, 20));
  lienzo->fillTriangle(cx, y0 - h * 2 / 3, cx - h / 2, y0 - 2, cx + h / 2, y0 - 2, rgb(0, 90, 15));
  lienzo->fillRect(cx - 1, y0 - 2, 2, 2, rgb(110, 60, 20));
}

void moverHumo() {
  for (int i = 0; i < N_HUMO; i++) {
    Humo &h = humo[i];
    if (h.vida == 0) {
      int c = random(3);
      int xs[] = { CASAS[0][0] + CASAS[0][1] - 6, CASAS[1][0] + CASAS[1][1] - 6, CASAS[2][0] + CASAS[2][1] - 6 };
      int ws[] = { CASAS[0][1], CASAS[1][1], CASAS[2][1] };
      int hs[] = { CASAS[0][2], CASAS[1][2], CASAS[2][2] };
      h.x = xs[c];
      h.y = (H - 3 - hs[c]) - ws[c] / 2 + 1;
      h.vida = random(30, 70);
    }
    h.y -= 0.25;
    h.x += 0.12 + sin((frame + i * 7) * 0.1) * 0.15;
    h.vida--;
    uint8_t g = 40 + h.vida;
    if (h.y > 0) lienzo->drawPixel((int)h.x, (int)h.y, rgb(g, g, g + 10));
  }
}

void escenaPapaNoel(uint32_t t) {
  lienzo->fillScreen(CIELO);
  for (int i = 0; i < N_ESTRELLAS; i++) {
    float b = 0.55 + 0.45 * sin(frame * 0.08 + estrellas[i].fase);
    uint8_t v = 60 + 180 * b;
    lienzo->drawPixel(estrellas[i].x, estrellas[i].y, rgb(v, v, v));
  }
  lienzo->fillCircle(W - 20, 12, 7, rgb(255, 240, 180));      // luna creciente
  lienzo->fillCircle(W - 17, 10, 6, CIELO);

  const uint16_t paredes[3] = { rgb(150, 80, 40), rgb(70, 70, 130), rgb(140, 40, 40) };
  for (int i = 0; i < 3; i++) dibujarCasa(CASAS[i][0], CASAS[i][1], CASAS[i][2], paredes[i]);
  for (int i = 0; i < 3; i++) dibujarPino(PINOS[i][0], PINOS[i][1]);
  moverHumo();

  // Trineo cruzando el cielo
  int sx = -70 + (int)(t * 0.022f);
  int by = 12 + (int)(3 * sin(t * 0.004f));
  bool paso = (frame / 5) % 2;
  dibujarSprite(SANTA, 14, sx, by);
  dibujarSprite(paso ? RENO_A : RENO_B, 10, sx + 29, by + 4);
  dibujarSprite(paso ? RENO_B : RENO_A, 10, sx + 48, by + 4);
  lienzo->drawLine(sx + 24, by + 7, sx + 40, by + 10, rgb(255, 190, 0));  // riendas
  lienzo->drawLine(sx + 42, by + 10, sx + 59, by + 10, rgb(255, 190, 0));

  // Estela de purpurina detrás del trineo
  for (int i = 0; i < 6; i++) {
    int px = sx - 2 - random(0, 18), py = by + 8 + random(-3, 5);
    lienzo->drawPixel(px, py, PALETA[random(5)]);
  }

  // "JO JO JO!" encima del trineo, a ratos
  if ((t / 700) % 3 != 2) {
    lienzo->setTextSize(1);
    lienzo->setTextColor(rgb(255, 255, 255));
    lienzo->setCursor(sx + 2, by - 10);
    lienzo->print("JO JO JO!");
  }
}

// ================== ESCENA 3: MUÑECO DE NIEVE ==================
void dibujarGuirnalda() {
  for (int x = 0; x < W; x++) {
    int y = 4 + (int)(2 * sin(x * 0.15));
    lienzo->drawPixel(x, y, rgb(0, 90, 0));
    if (x % 8 == 4) {
      int i = x / 8;
      bool on = ((i + frame / 6) % 3) != 0;               // luces que "corren"
      uint16_t c = on ? PALETA[(i + frame / 18) % 5] : rgb(40, 40, 40);
      lienzo->fillRect(x, y + 1, 2, 2, c);
    }
  }
}

void dibujarMunieco(int cx, uint32_t t) {
  uint16_t nieve = rgb(235, 235, 245), sombrero = rgb(40, 40, 40);
  lienzo->fillCircle(cx, 49, 11, nieve);
  lienzo->fillCircle(cx, 32, 8, nieve);
  lienzo->fillCircle(cx, 20, 6, nieve);
  lienzo->fillRect(cx - 7, 13, 15, 2, sombrero);
  lienzo->fillRect(cx - 4, 6, 9, 7, sombrero);
  lienzo->drawFastHLine(cx - 4, 11, 9, rgb(200, 0, 0));
  bool parpadea = (t % 3000) < 150;
  if (!parpadea) { lienzo->drawPixel(cx - 2, 18, 0); lienzo->drawPixel(cx + 2, 18, 0); }
  else           { lienzo->drawFastHLine(cx - 3, 18, 2, 0); lienzo->drawFastHLine(cx + 2, 18, 2, 0); }
  lienzo->drawFastHLine(cx, 20, 5, rgb(255, 120, 0));          // zanahoria
  lienzo->drawFastHLine(cx - 2, 22, 5, 0);                     // sonrisa
  lienzo->fillRect(cx - 6, 25, 13, 2, rgb(200, 0, 0));         // bufanda
  lienzo->fillRect(cx + 3, 26, 2, 6, rgb(200, 0, 0));
  for (int yy = 30; yy <= 38; yy += 4) lienzo->drawPixel(cx, yy, 0);
  uint16_t rama = rgb(110, 60, 20);
  lienzo->drawLine(cx - 8, 31, cx - 17, 24, rama);
  int saludo = (int)(4 * sin(t * 0.008f));                    // brazo derecho saluda
  lienzo->drawLine(cx + 8, 31, cx + 17, 22 + saludo, rama);
}

void escenaMunieco(uint32_t t) {
  lienzo->fillScreen(0);
  dibujarGuirnalda();
  dibujarMunieco(ESTRECHO ? 19 : 30, t);

  const char *lineas[] = { "FELICES", "FIESTAS" };
  int ys[] = { 16, 38 };
  lienzo->setTextSize(2);
  for (int k = 0; k < 2; k++) {
    int xt = ESTRECHO ? 40 : 60;
    int x0 = xt + (W - xt - (int)strlen(lineas[k]) * 12) / 2;
    for (int i = 0; lineas[k][i]; i++) {
      bool rojo = ((i + k + t / 500) % 2) == 0;
      lienzo->setTextColor(rojo ? rgb(220, 0, 0) : rgb(0, 180, 40));
      lienzo->setCursor(x0 + i * 12, ys[k]);
      lienzo->print(lineas[k][i]);
    }
  }
  for (int i = 0; i < 3; i++)                                  // destellos
    lienzo->drawPixel(random(ESTRECHO ? 42 : 64, W), random(10, 56), rgb(255, 255, 200));
}


// ================== ESCENA 4: CHIMENEA ==================
const int FY0 = 36, FW = 48, FH = 25;     // hueco del fuego
int FX0 = 72, CHX = 60;                    // x del fuego y de la chimenea (se ajustan en setup)
uint8_t calor[FH + 2][FW];

struct CopoVentana { float x, y, v; };
CopoVentana copoVentana[14];
const int VY0 = 12, VH = 30;                // ventana
int VX0 = 10, VW = 34;

uint16_t colorFuego(uint8_t v) {
  if (v < 40)  return rgb(v * 3, 0, 0);
  if (v < 120) return rgb(120 + (v - 40) * 3 / 2, (v - 40) * 6 / 5, 0);
  if (v < 200) return rgb(255, 96 + (v - 120) * 3 / 2, 0);
  return rgb(255, 230, (v - 200) * 4);
}

void moverFuego() {
  for (int x = 0; x < FW; x++) {
    calor[FH][x]     = random(150, 256);
    calor[FH + 1][x] = random(120, 256);
  }
  for (int y = 0; y < FH; y++)
    for (int x = 0; x < FW; x++) {
      int xl = max(0, x - 1), xr = min(FW - 1, x + 1);
      int suma = calor[y + 1][xl] + calor[y + 1][x] + calor[y + 1][xr] + calor[y + 2][x];
      int v = suma / 4 - random(0, 16);
      if (x < 4 || x > FW - 5) v -= 12;               // llamas más bajas en los lados
      calor[y][x] = constrain(v, 0, 255);
    }
}

void dibujarCalcetin(int x, char letra, bool rojo) {
  uint16_t c = rojo ? rgb(255, 20, 20) : rgb(0, 160, 50);
  uint16_t borde = rgb(15, 5, 0);
  // Contorno oscuro para separarlo de los ladrillos
  lienzo->fillRect(x - 1, 15, 11, 5, borde);
  lienzo->fillRect(x, 18, 9, 10, borde);
  lienzo->fillRect(x, 25, 12, 6, borde);
  // Calcetín
  lienzo->fillRect(x, 16, 9, 3, rgb(255, 255, 255));      // puño blanco
  lienzo->fillRect(x + 1, 19, 7, 8, c);                   // pierna
  lienzo->fillRect(x + 1, 26, 10, 4, c);                  // pie
  lienzo->fillRect(x + 9, 26, 2, 4, rgb(255, 255, 255));  // punta blanca
  lienzo->fillRect(x + 1, 28, 2, 2, rgb(255, 255, 255));  // talón blanco
  lienzo->drawPixel(x + 10, 26, borde);
  lienzo->setTextSize(1);
  lienzo->setTextColor(rgb(255, 255, 255));
  lienzo->setCursor(x + 2, 19);
  lienzo->print(letra);
}

void escenaChimenea(uint32_t t) {
  // Pared con papel pintado
  lienzo->fillScreen(rgb(40, 18, 10));
  for (int x = 4; x < W; x += 8) lienzo->drawFastVLine(x, 0, H, rgb(55, 26, 14));

  // Ventana con nieve
  lienzo->fillRect(VX0, VY0, VW, VH, rgb(0, 0, 40));
  for (int i = 0; i < 14; i++) {
    CopoVentana &c = copoVentana[i];
    c.y += c.v;
    if (c.y >= VY0 + VH - 3) { c.y = VY0; c.x = VX0 + random(VW); c.v = random(15, 50) / 100.0; }
    lienzo->drawPixel((int)c.x, (int)c.y, rgb(230, 230, 240));
  }
  lienzo->fillRect(VX0, VY0 + VH - 3, VW, 3, rgb(200, 200, 215));
  lienzo->drawRect(VX0 - 1, VY0 - 1, VW + 2, VH + 2, rgb(110, 60, 25));
  lienzo->drawFastVLine(VX0 + VW / 2, VY0, VH, rgb(110, 60, 25));
  lienzo->drawFastHLine(VX0, VY0 + VH / 2, VW, rgb(110, 60, 25));

  // Chimenea de ladrillo
  lienzo->fillRect(CHX, 16, 72, H - 19, rgb(95, 30, 18));
  for (int y = 16; y < H - 3; y += 4) {
    lienzo->drawFastHLine(CHX, y, 72, rgb(50, 16, 8));
    int desfase = ((y / 4) % 2) * 4;
    for (int x = CHX + desfase; x < CHX + 72; x += 8) lienzo->drawFastVLine(x, y, 4, rgb(50, 16, 8));
  }
  lienzo->fillRect(CHX - 4, 12, 80, 4, rgb(100, 55, 20));      // repisa
  lienzo->drawFastHLine(CHX - 4, 12, 80, rgb(150, 90, 40));

  // Hueco y fuego
  lienzo->fillRect(FX0 - 3, FY0 - 3, FW + 6, H - FY0, rgb(60, 20, 10));
  lienzo->fillRect(FX0, FY0, FW, H - 3 - FY0, 0);
  moverFuego();
  for (int y = 0; y < FH; y++)
    for (int x = 0; x < FW; x++) {
      uint8_t v = calor[y][x];
      if (v > 15 && FY0 + y < H - 3) lienzo->drawPixel(FX0 + x, FY0 + y, colorFuego(v));
    }
  lienzo->fillRect(FX0 + 6, H - 7, 36, 3, rgb(90, 50, 20));    // troncos
  lienzo->drawLine(FX0 + 10, H - 4, FX0 + 38, H - 9, rgb(110, 60, 25));

  // Calcetines con el nombre
  for (int i = 0; NOMBRE[i] && i < 4; i++)
    dibujarCalcetin(CHX + 4 + i * 17, NOMBRE[i], i % 2 == 0);

  // Velas en la repisa
  int velas[] = { CHX, CHX + 70 };
  for (int k = 0; k < 2; k++) {
    lienzo->fillRect(velas[k], 7, 2, 5, rgb(240, 240, 230));
    lienzo->drawPixel(velas[k], 5 + random(0, 2), rgb(255, 200, 0));
    lienzo->drawPixel(velas[k] + random(0, 2), 6, rgb(255, 120, 0));
  }

  // Abeto con luces a la derecha
  int pinoX = ESTRECHO ? W - 9 : 166, pinoH = ESTRECHO ? 30 : 44;
  dibujarPino(pinoX, pinoH);
  for (int i = 0; i < 9; i++) {
    int ly = H - 8 - i * (pinoH / 11), lx = pinoX + ((i % 2) ? -1 : 1) * (2 + i % 3 * 2);
    if (((i + frame / 8) % 3) != 0) lienzo->drawPixel(lx, ly, PALETA[i % 5]);
  }
  lienzo->fillRect(0, H - 3, W, 3, rgb(70, 40, 20));      // suelo de madera
}

// ================== MENSAJES DESDE EL MÓVIL ==================
WebServer servidor(80);
DNSServer dns;

volatile bool cambioPantalla = false;   // el móvil ha pedido otra pantalla
int brillo = BRILLO;           // brillo actual (ajustable desde el móvil)
int escenaFija = -1;           // -1 = bucle; 0-3 = siempre la misma pantalla
bool fundirEntrada = false;    // fundido al cambiar de pantalla desde el móvil
char mensajeTxt[64];
int mensajeColor = 0;          // 0 arcoíris, 1 rojo, 2 verde, 3 azul, 4 amarillo, 5 blanco
int mensajeIcono = 0;          // 0 ninguno, 1 corazón, 2 árbol, 3 estrella, 4 Papá Noel, 5 regalo, 6 risa
bool mostrandoMensaje = false;
int mensajeX = 0, mensajeVueltas = 0;
uint32_t mensajeInicio = 0;
const int ICONO_ANCHO = 50;
const int TAM_LETRA = 4;       // 24 x 32 px por letra

const uint16_t COLORES_MSG[] = { 0, rgb(255, 30, 30), rgb(0, 200, 60), rgb(40, 120, 255),
                                 rgb(255, 210, 0), rgb(255, 255, 255) };

// ---------- Emojis dibujados (11x11, se pintan al doble) ----------
const char *const EMOJI_SPR[17][11] = {
{ "..HH...HH..", ".HHHH.HHHH.", "HHwHHHHHHHH", "HHHHHHHHHHH", "HHHHHHHHHHH", ".HHHHHHHHH.",
  "..HHHHHHH..", "...HHHHH...", "....HHH....", ".....H.....", "..........." },             // 0 corazón
{ "...YYYYY...", ".YYYYYYYYY.", ".YYkYYYkYY.", "YYYkYYYkYYY", "YYYYYYYYYYY", "YkYYYYYYYkY",
  "YYkYYYYYkYY", ".YYkkkkkYY.", ".YYYYYYYYY.", "...YYYYY...", "..........." },             // 1 sonrisa
{ "...YYYYY...", ".YYYYYYYYY.", ".YkYkYYkYkY", "BYYYYYYYYYB", "BYkkkkkkkYB", "YYkrrrrrkYY",
  "YYkrrrrrkYY", ".YYkkkkkYY.", ".YYYYYYYYY.", "...YYYYY...", "..........." },             // 2 risa
{ "...YYYYY...", ".YYYYYYYYY.", ".YHHYYYHHY.", "YYHHYYYHHYY", "YYYYYYYYYYY", "YkYYYYYYYkY",
  "YYkYYYYYkYY", ".YYkkkkkYY.", ".YYYYYYYYY.", "...YYYYY...", "..........." },             // 3 enamorado
{ "....rrrr...", "...rrrrrrw.", "..wwwwwww..", "..sksssks..", "..sssrsss..", ".wwsssssww.",
  ".wwwwwwwww.", ".wwwwwwwww.", "..wwwwwww..", "...wwwww...", "....www...." },             // 4 Papá Noel
{ ".....y.....", "....GGG....", "...GGrGG...", "..GGGGGGG..", "...GGBGG...", "..GGGGGGG..",
  ".GGyGGGGGG.", "GGGGGGGrGGG", "....nnn....", "....nnn....", "..........." },             // 5 árbol
{ ".....y.....", ".....y.....", "....yyy....", "yyyyyyyyyyy", ".yyyyyyyyy.", "..yyyyyyy..",
  "..yyyyyyy..", ".yyyy.yyyy.", ".yyy...yyy.", "yy.......yy", "..........." },             // 6 estrella
{ "...yy.yy...", "....yyy....", "rrrrryrrrrr", "rrrrryrrrrr", "yyyyyyyyyyy", ".rrrryrrrr.",
  ".rrrryrrrr.", ".rrrryrrrr.", ".rrrryrrrr.", ".rrrryrrrr.", "..........." },             // 7 regalo
{ "...kkkkk...", "...kkkkk...", "..kkkkkkk..", "...wwwww...", "...wkwkw...", "...wwoww...",
  "..rrrrrrr..", "..wwwkwww..", ".wwwwwwwww.", ".wwwwkwwww.", "..wwwwwww.." },             // 8 muñeco
{ ".....y.....", "....yyy....", "...yyyyy...", "...yyyyy...", "..yyyyyyy..", "..yyyyyyy..",
  ".yyyyyyyyy.", "yyyyyyyyyyy", ".....n.....", "...rr.rr...", "..........." },             // 9 campana
{ ".....w.....", "..w..w..w..", "...w.w.w...", "....www....", "wwwwwwwwwww", "....www....",
  "...w.w.w...", "..w..w..w..", ".....w.....", "...........", "..........." },             // 10 copo
{ "....ss.....", "....ss.....", "...sss.....", "..ssss.....", "BBsssssss..", "BBssssss...",
  "BBsssssss..", "BBssssss...", "BBsssssss..", "BBsssss....", "..........." },             // 11 pulgar
{ "r....y..B..", "..G.....r..", "....y..G...", ".B...yyy...", "....yyyy..G", "...yyyyy...",
  "..yyyyyy.r.", ".yyrrryy...", "yyyyyyy....", "yyyrr......", "yy........." },             // 12 fiesta
{ "d.d.....d.d", "ddd.....ddd", ".dd.....dd.", "..dbbbbbd..", "..bbbbbbb..", "..bkbbbkb..",
  "..bbbbbbb..", "...bbbbb...", "...bbbbb...", "....bNb....", "..........." },             // 13 reno
{ "nn.......nn", "nnn.....nnn", "nnwwwwwwwnn", "nwwkwwwkwwn", ".wwwwwwwww.", ".wwwwkwwww.",
  "..wwkkkww..", "..wwwrwww..", "...wwwww...", "...........", "..........." },             // 14 perro
{ "o.........o", "oo.......oo", "ooooooooooo", "ooGoooooGoo", "ooGoooooGoo", "ooooopooooo",
  "w.oowwwoo.w", ".w.ooooo.w.", "...ooooo...", "...........", "..........." },             // 15 gato
{ "...nnnnn...", ".nnnnnnnnn.", ".nnknnnnnn.", "nnnnnnnknnn", "nnnnnnnnnnn", "nknnnnnnnnn",
  "nnnnnknnnnn", ".nnnnnnnnk.", ".nnnnnnnnn.", "...nnnnn...", "..........." },             // 16 galleta
};

// Código interno (1-23) de cada emoji admitido; 0 = no admitido
uint8_t codigoEmoji(uint32_t cp) {
  switch (cp) {
    case 0x2764: case 0x1F496: case 0x1F497: case 0x1F493: case 0x1F495: case 0x1F498: return 1;
    case 0x1F9E1: return 2;
    case 0x1F49B: return 3;
    case 0x1F49A: return 4;
    case 0x1F499: return 5;
    case 0x1F49C: return 6;
    case 0x1F600: case 0x1F603: case 0x1F604: case 0x1F601: case 0x1F60A: case 0x1F642: case 0x263A: return 7;
    case 0x1F602: case 0x1F923: case 0x1F606: return 8;
    case 0x1F60D: case 0x1F970: case 0x1F618: return 9;
    case 0x1F385: case 0x1F936: return 11;
    case 0x1F384: return 12;
    case 0x2B50: case 0x1F31F: case 0x2728: return 13;
    case 0x1F381: return 14;
    case 0x26C4: case 0x2603: return 15;
    case 0x1F514: return 16;
    case 0x2744: return 17;
    case 0x1F44D: return 18;
    case 0x1F389: case 0x1F973: return 19;
    case 0x1F98C: return 20;
    case 0x1F436: case 0x1F415: return 21;
    case 0x1F431: case 0x1F408: return 22;
    case 0x1F36A: return 23;
  }
  return 0;
}

int spriteDeEmoji(uint8_t codigo) {
  if (codigo <= 6) return 0;
  const int tabla[] = { 1, 2, 3, -1, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16 };   // códigos 7..23
  return tabla[codigo - 7];
}

uint16_t colorEmoji(char ch, uint8_t codigo) {
  switch (ch) {
    case 'H': {
      const uint16_t corazones[] = { rgb(255, 0, 40), rgb(255, 130, 0), rgb(255, 220, 0),
                                     rgb(0, 200, 60), rgb(40, 120, 255), rgb(170, 60, 255) };
      return codigo >= 1 && codigo <= 6 ? corazones[codigo - 1] : rgb(255, 0, 40);
    }
    case 'w': return rgb(255, 255, 255);
    case 'Y': return rgb(255, 200, 0);
    case 'k': return 0;
    case 'r': return rgb(230, 0, 0);
    case 'B': return rgb(40, 120, 255);
    case 'G': return rgb(0, 160, 40);
    case 'y': return rgb(255, 215, 0);
    case 'n': return rgb(150, 90, 35);
    case 'd': return rgb(90, 50, 10);
    case 'b': return rgb(150, 95, 45);
    case 'o': return rgb(255, 140, 0);
    case 'p': return rgb(255, 120, 170);
    case 's': return rgb(255, 180, 130);
    case 'N': return (frame / 6) % 2 ? rgb(255, 0, 0) : rgb(110, 0, 0);
  }
  return 0;
}

// Pinta un emoji ocupando el hueco de una letra (24 x 32 px con letra tamaño 4)
void dibujarEmoji(uint8_t codigo, int x, int y) {
  int sp = spriteDeEmoji(codigo);
  if (sp < 0) return;
  int esc = TAM_LETRA / 2;                       // 2 con letra tamaño 4
  int ox = x + (6 * TAM_LETRA - 11 * esc) / 2, oy = y + (8 * TAM_LETRA - 11 * esc) / 2;
  for (int j = 0; j < 11; j++)
    for (int i = 0; i < 11; i++) {
      char ch = EMOJI_SPR[sp][j][i];
      if (ch != '.') lienzo->fillRect(ox + i * esc, oy + j * esc, esc, esc, colorEmoji(ch, codigo));
    }
}

// Convierte el texto UTF-8 del móvil a mayúsculas (fuente CP437) y emojis a códigos 1-23
void prepararMensaje(const String &entrada) {
  const uint8_t *s = (const uint8_t *)entrada.c_str();
  int n = 0;
  for (int i = 0; s[i] && n < (int)sizeof(mensajeTxt) - 1; ) {
    uint8_t c = s[i];
    uint32_t cp; int len;
    if (c < 0x80)              { cp = c;        len = 1; }
    else if ((c & 0xE0) == 0xC0) { cp = c & 0x1F; len = 2; }
    else if ((c & 0xF0) == 0xE0) { cp = c & 0x0F; len = 3; }
    else                       { cp = c & 0x07; len = 4; }
    int k = 1;
    for (; k < len && s[i + k]; k++) cp = (cp << 6) | (s[i + k] & 0x3F);
    i += k;

    char r = 0;
    if (cp < 0x80)                                  r = (cp == '\n' || cp == '\r') ? ' ' : toupper((int)cp);
    else if (cp == 0xD1 || cp == 0xF1)              r = (char)0xA5;      // Ñ
    else if (cp == 0xDC || cp == 0xFC)              r = (char)0x9A;      // Ü
    else if (cp == 0xA1)                            r = (char)0xAD;      // ¡
    else if (cp == 0xBF)                            r = (char)0xA8;      // ¿
    else if (cp == 0xC7 || cp == 0xE7)              r = 'C';
    else if ((cp >= 0xC0 && cp <= 0xC5) || (cp >= 0xE0 && cp <= 0xE5)) r = 'A';
    else if ((cp >= 0xC8 && cp <= 0xCB) || (cp >= 0xE8 && cp <= 0xEB)) r = 'E';
    else if ((cp >= 0xCC && cp <= 0xCF) || (cp >= 0xEC && cp <= 0xEF)) r = 'I';
    else if ((cp >= 0xD2 && cp <= 0xD6) || (cp >= 0xF2 && cp <= 0xF6)) r = 'O';
    else if ((cp >= 0xD9 && cp <= 0xDB) || (cp >= 0xF9 && cp <= 0xFB)) r = 'U';
    else                                            r = (char)codigoEmoji(cp);   // 0 si no se conoce
    if (r) mensajeTxt[n++] = r;
  }
  while (n > 0 && mensajeTxt[n - 1] == ' ') n--;
  mensajeTxt[n] = 0;
}

void mostrarMensaje(const String &txt, int color, int icono) {
  prepararMensaje(txt);
  if (!mensajeTxt[0]) return;
  mensajeColor = constrain(color, 0, 5);
  mensajeIcono = constrain(icono, 0, 6);
  mostrandoMensaje = true;
  mensajeX = W;
  mensajeVueltas = 0;
  mensajeInicio = millis();
}

void dibujarSpriteGrande(const char *const *filas, int nFilas, int x, int y, int esc) {
  for (int j = 0; j < nFilas; j++)
    for (int i = 0; filas[j][i]; i++)
      if (filas[j][i] != '.') lienzo->fillRect(x + i * esc, y + j * esc, esc, esc, colorSprite(filas[j][i]));
}

void dibujarIcono(int icono, uint32_t t) {
  int cx = ICONO_ANCHO / 2, cy = H / 2 - 1;
  switch (icono) {
    case 1: {                                                    // corazón que late
      int r = 8 + (int)(1.5 * sin(t * 0.012f));
      uint16_t c = rgb(255, 0, 40);
      lienzo->fillCircle(cx - r + 1, cy - 4, r, c);
      lienzo->fillCircle(cx + r - 1, cy - 4, r, c);
      lienzo->fillTriangle(cx - 2 * r + 1, cy - 1, cx + 2 * r - 1, cy - 1, cx, cy + 2 * r + 2, c);
      lienzo->fillCircle(cx - r, cy - 7, 2, rgb(255, 150, 170));
      break;
    }
    case 2: {                                                    // árbol con luces
      uint16_t v = rgb(0, 130, 30);
      lienzo->fillTriangle(cx, 6, cx - 12, 26, cx + 12, 26, v);
      lienzo->fillTriangle(cx, 16, cx - 17, 42, cx + 17, 42, v);
      lienzo->fillTriangle(cx, 28, cx - 21, 54, cx + 21, 54, v);
      lienzo->fillRect(cx - 3, 54, 6, 6, rgb(110, 60, 20));
      for (int i = 0; i < 10; i++) {
        int ly = 18 + i * 4, lx = cx + ((i % 2) ? -1 : 1) * (3 + (i * 7) % (6 + i * 2));
        if (((i + frame / 8) % 3) != 0) lienzo->fillRect(lx, ly, 2, 2, PALETA[i % 5]);
      }
      lienzo->fillCircle(cx, 6, 2, (frame / 8) % 2 ? rgb(255, 220, 0) : rgb(255, 255, 180));
      break;
    }
    case 3: {                                                    // estrella que gira de brillo
      uint16_t o = (frame / 6) % 2 ? rgb(255, 210, 0) : rgb(255, 250, 150);
      lienzo->fillTriangle(cx, cy - 18, cx - 6, cy - 3, cx + 6, cy - 3, o);
      lienzo->fillTriangle(cx - 18, cy - 4, cx + 18, cy - 4, cx, cy + 7, o);
      lienzo->fillTriangle(cx, cy + 3, cx - 14, cy + 17, cx - 4, cy - 2, o);
      lienzo->fillTriangle(cx, cy + 3, cx + 14, cy + 17, cx + 4, cy - 2, o);
      for (int i = 0; i < 3; i++) lienzo->drawPixel(cx - 20 + random(40), cy - 20 + random(40), rgb(255, 255, 255));
      break;
    }
    case 4:                                                      // Papá Noel en su trineo
      dibujarSpriteGrande(SANTA, 14, 0, cy - 14 + (int)(2 * sin(t * 0.006f)), 2);
      break;
    case 5: {                                                    // regalo
      lienzo->fillRect(cx - 15, cy - 8, 30, 24, rgb(200, 0, 0));
      lienzo->fillRect(cx - 17, cy - 14, 34, 7, rgb(230, 20, 20));
      lienzo->fillRect(cx - 3, cy - 14, 6, 30, rgb(255, 210, 0));
      lienzo->fillCircle(cx - 6, cy - 18, 4, rgb(255, 210, 0));
      lienzo->fillCircle(cx + 6, cy - 18, 4, rgb(255, 210, 0));
      lienzo->fillCircle(cx, cy - 16, 2, rgb(255, 160, 0));
      break;
    }
    case 6: {                                                    // carita riendo
      lienzo->fillCircle(cx, cy, 20, rgb(255, 200, 0));
      bool guino = (t % 2000) < 200;
      lienzo->fillRect(cx - 9, cy - 8, 4, guino ? 1 : 5, 0);
      lienzo->fillRect(cx + 5, cy - 8, 4, 5, 0);
      lienzo->fillCircle(cx, cy + 5, 10, 0);
      lienzo->fillRect(cx - 11, cy - 6, 22, 11, rgb(255, 200, 0));
      lienzo->fillRect(cx - 6, cy + 11, 12, 3, rgb(255, 60, 80));
      break;
    }
  }
}

void pantallaMensaje() {
  uint32_t t = millis() - mensajeInicio;
  lienzo->fillScreen(0);
  int y = (H - 8 * TAM_LETRA) / 2;
  int ancho = strlen(mensajeTxt) * 6 * TAM_LETRA;
  int x0 = mensajeIcono ? ICONO_ANCHO + 4 : 0;
  bool cabe = ancho <= W - x0;

  lienzo->setTextSize(TAM_LETRA);
  lienzo->setTextWrap(false);
  int x = cabe ? x0 + (W - x0 - ancho) / 2 : mensajeX;
  int salto = cabe ? (int)(2 * sin(t * 0.008f)) : 0;          // los mensajes cortos botan un poco
  for (int i = 0; mensajeTxt[i]; i++) {
    uint16_t c = mensajeColor == 0 ? arcoiris((uint8_t)(i * 30 + frame * 4)) : COLORES_MSG[mensajeColor];
    int lx = x + i * 6 * TAM_LETRA, ly = y + ((i % 2) ? salto : -salto);
    uint8_t ch = (uint8_t)mensajeTxt[i];
    if (ch < 32) { dibujarEmoji(ch, lx, ly); continue; }
    lienzo->setTextColor(c);
    lienzo->setCursor(lx, ly);
    lienzo->print(mensajeTxt[i]);
  }

  if (mensajeIcono) {
    lienzo->fillRect(0, 0, ICONO_ANCHO + 2, H, 0);
    dibujarIcono(mensajeIcono, t);
  }

  // Se muestra unas vueltas (o 15 s si cabe entero) y vuelven las escenas
  if (cabe) {
    if (t > 15000) mostrandoMensaje = false;
  } else {
    mensajeX -= 2;
    if (mensajeX < x0 - ancho) { mensajeX = W; if (++mensajeVueltas >= 3) mostrandoMensaje = false; }
  }
}

// ================== ESCENA 5: FUEGOS ARTIFICIALES ==================
struct Particula { float x, y, vx, vy; uint8_t r, g, b, vida, vidaMax; bool purpurina; };
const int MAX_PART = 240;
Particula part[MAX_PART];

const int MAX_COHETES = 5;
Cohete cohetes[MAX_COHETES];
uint32_t proximoCohete = 0;

const uint8_t COLORES_FUEGO[][3] = { {255, 40, 40}, {40, 255, 80}, {60, 120, 255}, {255, 220, 40},
                                     {255, 60, 220}, {60, 240, 255}, {255, 140, 0}, {255, 255, 255} };

void nuevaParticula(float x, float y, float vx, float vy, const uint8_t *c, uint8_t vida, bool purpurina) {
  for (int i = 0; i < MAX_PART; i++)
    if (part[i].vida == 0) {
      part[i] = { x, y, vx, vy, c[0], c[1], c[2], vida, vida, purpurina };
      return;
    }
}

void explotar(const Cohete &k) {
  const uint8_t *c1 = COLORES_FUEGO[random(8)], *c2 = COLORES_FUEGO[random(8)];
  switch (k.tipo) {
    case 0:                                                   // esfera
      for (int i = 0; i < 45; i++) {
        float a = random(0, 628) / 100.0, v = random(30, 140) / 100.0;
        nuevaParticula(k.x, k.y, cos(a) * v, sin(a) * v * 0.8, c1, random(35, 60), false);
      }
      break;
    case 1:                                                   // doble anillo
      for (int i = 0; i < 32; i++) {
        float a = i * 6.283 / 32;
        nuevaParticula(k.x, k.y, cos(a) * 1.5, sin(a) * 1.2, c1, 50, false);
        nuevaParticula(k.x, k.y, cos(a) * 0.8, sin(a) * 0.65, c2, 45, false);
      }
      break;
    case 2: {                                                 // corazón
      const uint8_t rosa[3] = { 255, 50, 120 };
      for (int i = 0; i < 40; i++) {
        float t = i * 6.283 / 40;
        float hx = 16 * pow(sin(t), 3), hy = -(13 * cos(t) - 5 * cos(2 * t) - 2 * cos(3 * t) - cos(4 * t));
        nuevaParticula(k.x, k.y, hx * 0.09, hy * 0.08, rosa, 55, false);
      }
      break;
    }
    default:                                                  // purpurina dorada
      for (int i = 0; i < 50; i++) {
        float a = random(0, 628) / 100.0, v = random(20, 120) / 100.0;
        nuevaParticula(k.x, k.y, cos(a) * v, sin(a) * v * 0.8, COLORES_FUEGO[3], random(40, 70), true);
      }
  }
}

void escenaFuegos(uint32_t t) {
  lienzo->fillScreen(CIELO);
  for (int i = 0; i < N_ESTRELLAS; i++) lienzo->drawPixel(estrellas[i].x, estrellas[i].y, rgb(70, 70, 90));

  // Lanzar cohetes
  if (millis() > proximoCohete) {
    for (int i = 0; i < MAX_COHETES; i++)
      if (!cohetes[i].activo) {
        cohetes[i] = { (float)random(20, W - 20), (float)(H - 14), -random(130, 180) / 100.0f,
                       (float)random(8, 28), (uint8_t)random(4), true };
        break;
      }
    proximoCohete = millis() + random(300, 800);
  }

  // Mover cohetes con su estela
  for (int i = 0; i < MAX_COHETES; i++) {
    Cohete &k = cohetes[i];
    if (!k.activo) continue;
    k.y += k.vy;
    k.vy += 0.018;
    const uint8_t chispa[3] = { 255, 180, 80 };
    if (random(2)) nuevaParticula(k.x + random(-1, 2) * 0.3, k.y + 1, 0, 0.15, chispa, 10, false);
    lienzo->drawPixel((int)k.x, (int)k.y, rgb(255, 230, 180));
    if (k.y <= k.objetivo || k.vy > -0.25) { explotar(k); k.activo = false; }
  }

  // Partículas: gravedad, rozamiento y se apagan poco a poco
  for (int i = 0; i < MAX_PART; i++) {
    Particula &p = part[i];
    if (!p.vida) continue;
    p.x += p.vx; p.y += p.vy;
    p.vx *= 0.97; p.vy = p.vy * 0.97 + 0.025;
    p.vida--;
    float f = (float)p.vida / p.vidaMax;
    f = f * sqrt(f);                                          // se apagan suave pero brillan más
    if (p.purpurina && random(3) == 0) f = 1.0;               // destellos
    if (p.y < H - 3)
      lienzo->drawPixel((int)p.x, (int)p.y, rgb(p.r * f, p.g * f, p.b * f));
  }

  // Ciudad al fondo con ventanas encendidas
  const int edif[][3] = { {0, 10, 14}, {14, 7, 12}, {26, 16, 10}, {36, 9, 16}, {52, 12, 11}, {64, 8, 18},
                          {72, 14, 9}, {86, 6, 15}, {98, 18, 12}, {116, 9, 17}, {125, 13, 10},
                          {138, 7, 13}, {151, 15, 16}, {166, 10, 11}, {176, 16, 14} };
  for (auto &e : edif) {
    int x = e[0], w = e[2] + 2, h = e[1];
    lienzo->fillRect(x, H - 3 - h, w, h, rgb(20, 20, 35));
    for (int yy = H - h; yy < H - 4; yy += 3)
      for (int xx = x + 2; xx < x + w - 1; xx += 3)
        if (((xx * 7 + yy * 13) % 5) < 2) lienzo->drawPixel(xx, yy, rgb(200, 160, 40));
  }
  lienzo->fillRect(0, H - 3, W, 3, rgb(15, 15, 25));

  // "FELIZ 2027" brillando a mitad del pase
  if (t > 5000) {
    const char *txt = "FELIZ 2027";
    lienzo->setTextSize(2);
    int x0 = (W - (int)strlen(txt) * 12) / 2;
    for (int i = 0; txt[i]; i++) {
      lienzo->setTextColor(arcoiris((uint8_t)(i * 25 + frame * 5)));
      lienzo->setCursor(x0 + i * 12, 22);
      lienzo->print(txt[i]);
    }
  }
}

// ================== FOTOS Y VÍDEOS DESDE EL MÓVIL ==================
uint16_t *fotoBuf = nullptr;        // foto guardada (RGB565, W x H)
size_t subidaPos = 0;
bool hayFoto = false;
bool videoActivo = false;
uint32_t ultimoFrameVideo = 0;

bool reservarFoto() {
  if (!fotoBuf) fotoBuf = (uint16_t *)malloc(W * H * 2);
  return fotoBuf != nullptr;
}

void cargarFoto() {
  File f = LittleFS.open("/foto.bin", "r");
  if (!f) return;
  if (f.size() == (size_t)(W * H * 2) && reservarFoto()) hayFoto = f.read((uint8_t *)fotoBuf, W * H * 2) == (size_t)(W * H * 2);
  f.close();
}

// Foto: llega en RGB565 (24 KB) y se guarda en la flash
void subidaFoto() {
  HTTPUpload &u = servidor.upload();
  if (u.status == UPLOAD_FILE_START) {
    subidaPos = 0;
    reservarFoto();
  } else if (u.status == UPLOAD_FILE_WRITE && fotoBuf) {
    size_t n = min((size_t)u.currentSize, (size_t)(W * H * 2) - subidaPos);
    memcpy((uint8_t *)fotoBuf + subidaPos, u.buf, n);
    subidaPos += n;
  } else if (u.status == UPLOAD_FILE_END && fotoBuf && subidaPos == (size_t)(W * H * 2)) {
    hayFoto = true;
    File f = LittleFS.open("/foto.bin", "w");
    if (f) { f.write((uint8_t *)fotoBuf, W * H * 2); f.close(); }
    escenaFija = 5;
    cambioPantalla = true;
  }
}

// Vídeo en directo: cada fotograma llega en RGB332, a tamaño completo (W x H) o en calidad ligera (W/2 x H/2)
uint8_t frameBuf[PANEL_RES_X * COLUMNAS * PANEL_RES_Y * (FILAS - 1)];   // zona de escenas (192x64)

uint16_t de332(uint8_t b) {
  uint8_t r = (b >> 5) & 7, g = (b >> 2) & 7, bl = b & 3;
  return ((r * 31 / 7) << 11) | ((g * 63 / 7) << 5) | (bl * 31 / 3);
}

void subidaFrame() {
  HTTPUpload &u = servidor.upload();
  if (u.status == UPLOAD_FILE_START) {
    subidaPos = 0;
  } else if (u.status == UPLOAD_FILE_WRITE) {
    size_t n = min((size_t)u.currentSize, sizeof(frameBuf) - subidaPos);
    memcpy(frameBuf + subidaPos, u.buf, n);
    subidaPos += n;
  } else if (u.status == UPLOAD_FILE_END) {
    uint16_t *dst = lienzo->getBuffer();
    if (subidaPos == (size_t)(W * H)) {                       // calidad alta
      for (int i = 0; i < W * H; i++) dst[i] = de332(frameBuf[i]);
    } else if (subidaPos == (size_t)(W * H / 4)) {            // calidad ligera: se amplía x2
      for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) dst[y * W + x] = de332(frameBuf[(y / 2) * (W / 2) + x / 2]);
    } else return;                                            // fotograma incompleto: se descarta
    videoActivo = true;
    ultimoFrameVideo = millis();
  }
}

void escenaFoto() {
  if (hayFoto) memcpy(lienzo->getBuffer(), fotoBuf, W * H * 2);
  else lienzo->fillScreen(0);
}

// ---------- Página web del móvil ----------
const char PAGINA[] PROGMEM = R"HTML(<!DOCTYPE html><html lang="es"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Panel de Navidad</title><style>
body{margin:0;font-family:sans-serif;background:#0b1a2e;color:#fff;text-align:center}
h1{font-size:22px;margin:14px 0 8px;color:#ffd24d}
.rej{display:grid;grid-template-columns:1fr 1fr;gap:10px;padding:0 12px}
.p{font-size:20px;padding:14px 6px;border:0;border-radius:16px;background:#1e3a5f;color:#fff}
.p span{display:block;font-size:44px}
#zona{padding:14px 12px 4px;display:flex;gap:8px}
#txt{flex:1;font-size:22px;padding:12px;border-radius:12px;border:0;min-width:0}
#mic{font-size:30px;width:64px;border:0;border-radius:12px;background:#ffd24d}
#env{margin:10px 12px;width:calc(100% - 24px);font-size:24px;padding:14px;border:0;border-radius:14px;background:#1fa34a;color:#fff}
.cols{display:flex;justify-content:center;gap:12px;padding:6px}
.c{width:44px;height:44px;border-radius:50%;border:3px solid transparent}
.c.sel{border-color:#fff;transform:scale(1.15)}
.emo{display:flex;flex-wrap:wrap;justify-content:center;gap:4px;padding:10px 8px 0}
.e{font-size:30px;width:48px;height:48px;border:0;border-radius:10px;background:#1e3a5f;padding:0}
.pan{display:grid;grid-template-columns:repeat(4,1fr);gap:6px;padding:0 10px 6px}
.s{font-size:12px;padding:8px 2px;border:3px solid transparent;border-radius:12px;background:#1e3a5f;color:#fff}
.s span{display:block;font-size:30px}.s.sel{border-color:#ffd24d;background:#2c5282}
.fv{display:flex;gap:10px;padding:0 12px}.fv button{flex:1;font-size:20px;padding:14px 4px;border:0;border-radius:14px;background:#7b3fb5;color:#fff}
.ent{display:block;font-size:15px;padding:8px}#prev{width:calc(100% - 24px);image-rendering:pixelated;border-radius:6px;background:#000}
#prev{touch-action:none;cursor:grab}.ayuda{font-size:14px;color:#cdd;padding:4px 12px}
.zm{display:flex;align-items:center;gap:8px;padding:4px 12px;font-size:22px}.zm input{flex:1}
.zm button{font-size:15px;padding:8px 10px;border:0;border-radius:10px;background:#1e3a5f;color:#fff}
#envfoto{margin:6px 12px;width:calc(100% - 24px);font-size:20px;padding:12px;border:0;border-radius:12px;background:#1fa34a;color:#fff}
#parar{margin:8px 12px;width:calc(100% - 24px);font-size:20px;padding:12px;border:0;border-radius:12px;background:#c62828;color:#fff}
#av{min-height:26px;font-size:18px;color:#9fe1cb;padding:4px 12px}
</style></head><body>
<h1>Panel de Navidad</h1>
<div class="pan" id="pan"></div>
<div class="zm">&#128262;<input type="range" id="brillo" min="5" max="128" value="40"><span id="bv">40</span></div>
<h1 style="font-size:18px">Fotos y videos</h1>
<div class="fv"><button id="bfoto">&#128247; Foto</button><button id="bvid">&#127916; Video o GIF</button></div>
<label class="ent"><input type="checkbox" id="entera"> Verla entera (sin recortar)</label>
<canvas id="prev" width="192" height="64"></canvas>
<div id="edit" hidden><div class="ayuda">Arrastra la imagen para elegir qu&eacute; parte se ve. Pellizca o usa la barra para el zoom.</div>
<div class="zm">&#128269;<input type="range" id="zoom" min="50" max="400" value="100"><button id="centrar">Centrar</button></div>
<button id="envfoto">ENVIAR FOTO AL PANEL</button></div>
<button id="parar" hidden>&#9209; Parar video</button>
<input type="file" id="ffoto" accept="image/*" hidden><input type="file" id="fvid" accept="video/*,image/gif" hidden>
<h1 style="font-size:18px">Mensajes</h1>
<div class="cols" id="cols"></div>
<div class="rej" id="rej"></div>
<div id="emo" class="emo"></div>
<div id="zona"><input id="txt" maxlength="120" placeholder="Toca emojis, escribe o habla..."><button id="mic">&#127908;</button></div>
<button id="env">MOSTRAR EN EL PANEL</button>
<div id="av"></div>
<script>
const P=[['&#10084;&#65039;','TE QUIERO',1],['&#127877;','HOLA PAPA NOEL',4],['&#127876;','FELIZ NAVIDAD',2],
['&#11088;','ERES UNA ESTRELLA',3],['&#127873;','QUIERO REGALOS',5],['&#128514;','JA JA JA',6]];
const C=[['0',"conic-gradient(red,yellow,lime,cyan,blue,magenta,red)"],['1','#ff2020'],['2','#00c83c'],['3','#2878ff'],['4','#ffd200'],['5','#ffffff']];
let col='0',ico=0;const av=document.getElementById('av'),txt=document.getElementById('txt');
function aviso(m){av.textContent=m}
function enviar(t,i){if(!t.trim())return;fetch('/msg?t='+encodeURIComponent(t)+'&c='+col+'&i='+i)
.then(()=>aviso('Enviado! Mira el panel')).catch(()=>aviso('No llega al panel'))}
const cols=document.getElementById('cols');
C.forEach(([v,bg],k)=>{const d=document.createElement('div');d.className='c'+(k==0?' sel':'');d.style.background=bg;
d.onclick=()=>{col=v;[...cols.children].forEach(x=>x.classList.remove('sel'));d.classList.add('sel')};cols.appendChild(d)});
const rej=document.getElementById('rej');
P.forEach(([e,t,i])=>{const b=document.createElement('button');b.className='p';b.innerHTML='<span>'+e+'</span>'+t;
b.onclick=()=>enviar(t,i);rej.appendChild(b)});
const S=[[-1,0x1F501,'Todas'],[0,0x1F384,'Arbol'],[1,0x1F385,'Papa Noel'],[2,0x26C4,'Muneco'],[3,0x1F525,'Chimenea'],[4,0x1F386,'Fuegos'],[5,0x1F5BC,'Foto']];
const pan=document.getElementById('pan');
function marcar(n){[...pan.children].forEach(b=>b.classList.toggle('sel',+b.dataset.n===n))}
S.forEach(([n,cp,t])=>{const b=document.createElement('button');b.className='s';b.dataset.n=n;
b.innerHTML='<span>'+String.fromCodePoint(cp)+'</span>'+t;
b.onclick=()=>fetch('/escena?n='+n).then(()=>{marcar(n);aviso(n<0?'Pasan todas en bucle':'Pantalla fija')});pan.appendChild(b)});
const br=document.getElementById('brillo'),bv=document.getElementById('bv');let tb=null;
br.oninput=()=>{bv.textContent=br.value;clearTimeout(tb);tb=setTimeout(()=>fetch('/brillo?v='+br.value),150)};
fetch('/estado').then(r=>r.json()).then(e=>{marcar(e.escena);if(e.brillo){br.value=e.brillo;bv.textContent=e.brillo}}).catch(()=>{});
const PW=192,PH=64,PN=PW*PH;const cv=document.createElement('canvas');cv.width=PW;cv.height=PH;const cx=cv.getContext('2d',{willReadFrequently:true});
const prev=document.getElementById('prev').getContext('2d'),entera=document.getElementById('entera'),parar=document.getElementById('parar');
const GA=new Uint8Array(256).map((_,i)=>Math.round(255*Math.pow(i/255,1.8)));
let zoom=1,ox=0,oy=0,fuente=null;
function pintar(src,sw,sh){cx.fillStyle='#000';cx.fillRect(0,0,PW,PH);
const r=(entera.checked?Math.min(PW/sw,PH/sh):Math.max(PW/sw,PH/sh))*zoom,w=sw*r,h=sh*r;
cx.drawImage(src,(PW-w)/2+ox,(PH-h)/2+oy,w,h);prev.drawImage(cv,0,0)}
function redibujar(){if(fuente&&!enviando)pintar(fuente,fuente.naturalWidth,fuente.naturalHeight)}
const zr=document.getElementById('zoom'),pv=document.getElementById('prev'),ed=document.getElementById('edit');
function reset(){zoom=1;ox=0;oy=0;zr.value=100;redibujar()}
zr.oninput=()=>{zoom=zr.value/100;redibujar()};document.getElementById('centrar').onclick=reset;
entera.addEventListener('change',redibujar);
const ptrs=new Map();let pinch=0;
pv.addEventListener('pointerdown',e=>{pv.setPointerCapture(e.pointerId);ptrs.set(e.pointerId,{x:e.clientX,y:e.clientY})});
pv.addEventListener('pointermove',e=>{if(!ptrs.has(e.pointerId))return;const a=ptrs.get(e.pointerId),k=PW/pv.clientWidth;
if(ptrs.size==1){ox+=(e.clientX-a.x)*k;oy+=(e.clientY-a.y)*k}
ptrs.set(e.pointerId,{x:e.clientX,y:e.clientY});
if(ptrs.size==2){const [p1,p2]=[...ptrs.values()],d=Math.hypot(p1.x-p2.x,p1.y-p2.y);
if(pinch)zoom=Math.min(4,Math.max(0.5,zoom*d/pinch));pinch=d;zr.value=Math.round(zoom*100)}redibujar()});
const fin=e=>{ptrs.delete(e.pointerId);pinch=0};pv.addEventListener('pointerup',fin);pv.addEventListener('pointercancel',fin);
function a565(){const d=cx.getImageData(0,0,PW,PH).data,o=new Uint16Array(PN);
for(let i=0,j=0;i<d.length;i+=4,j++){const r=GA[d[i]],g=GA[d[i+1]],b=GA[d[i+2]];o[j]=((r&248)<<8)|((g&252)<<3)|(b>>3)}return o.buffer}
function a332(){const d=cx.getImageData(0,0,PW,PH).data,o=new Uint8Array(PN);
for(let i=0,j=0;i<d.length;i+=4,j++){o[j]=(GA[d[i]]&224)|((GA[d[i+1]]&224)>>3)|(GA[d[i+2]]>>6)}return o.buffer}
function subir(url,buf,ms){const f=new FormData();f.append('f',new Blob([buf]),'f.bin');const c=new AbortController();
const t=setTimeout(()=>c.abort(),ms||15000);return fetch(url,{method:'POST',body:f,signal:c.signal}).finally(()=>clearTimeout(t))}
const cvL=document.createElement('canvas');cvL.width=PW/2;cvL.height=PH/2;const cxL=cvL.getContext('2d',{willReadFrequently:true});
function a332L(){cxL.drawImage(cv,0,0,PW/2,PH/2);const d=cxL.getImageData(0,0,PW/2,PH/2).data,o=new Uint8Array(PN/4);
for(let i=0,j=0;i<d.length;i+=4,j++){o[j]=(GA[d[i]]&224)|((GA[d[i+1]]&224)>>3)|(GA[d[i+2]]>>6)}return o.buffer}
const ffoto=document.getElementById('ffoto'),fvid=document.getElementById('fvid');let enviando=false;
document.getElementById('bfoto').onclick=()=>ffoto.click();document.getElementById('bvid').onclick=()=>fvid.click();
ffoto.onchange=()=>{const fl=ffoto.files[0];if(!fl)return;enviando=false;const im=new Image();
im.onload=()=>{fuente=im;ed.hidden=false;reset();aviso('Mueve la foto y pulsa ENVIAR')};
im.src=URL.createObjectURL(fl);ffoto.value=''};
fvid.onchange=async()=>{const fl=fvid.files[0];if(!fl)return;fvid.value='';enviando=false;await new Promise(r=>setTimeout(r,300));
let src,esVid=!fl.type.startsWith('image');
if(esVid){src=document.createElement('video');src.muted=true;src.loop=true;src.playsInline=true;src.setAttribute('playsinline','');
src.style.cssText='position:fixed;width:2px;height:2px;opacity:0';document.body.appendChild(src);src.src=URL.createObjectURL(fl);try{await src.play()}catch(e){}}
else{src=new Image();src.style.cssText='position:fixed;width:2px;height:2px;opacity:0';document.body.appendChild(src);src.src=URL.createObjectURL(fl)}
fuente=null;ed.hidden=true;zoom=1;ox=0;oy=0;zr.value=100;enviando=true;parar.hidden=false;let n=0;const t0=performance.now();
let ligera=false,media=100,buenos=0;
while(enviando){const sw=esVid?src.videoWidth:src.naturalWidth,sh=esVid?src.videoHeight:src.naturalHeight;
if(sw){pintar(src,sw,sh);const t1=performance.now();
try{await subir('/frame',ligera?a332L():a332(),2500);n++;const dt=performance.now()-t1;media=media*0.8+dt*0.2;
if(!ligera&&media>180){ligera=true;buenos=0}
if(ligera&&media<70&&++buenos>40){ligera=false;media=100}
aviso('Video: '+(n*1000/(performance.now()-t0)).toFixed(1)+' fps - calidad '+(ligera?'ligera':'alta'))}
catch(e){ligera=true;media=300;aviso('Conexion lenta, reintentando...');await new Promise(r=>setTimeout(r,300))}}
else await new Promise(r=>setTimeout(r,100))}
if(esVid)src.pause();src.remove();parar.hidden=true;fetch('/frame_fin');aviso('Video parado')};
parar.onclick=()=>{enviando=false};
document.getElementById('envfoto').onclick=()=>{if(!fuente)return;redibujar();aviso('Subiendo foto...');
subir('/foto',a565()).then(r=>r.text()).then(t=>{aviso(t=='ok'?'Foto en el panel y guardada':'No se pudo guardar');marcar(5)}).catch(()=>aviso('No llega al panel'))};
const E=[0x2764,0x1F9E1,0x1F49B,0x1F49A,0x1F499,0x1F49C,0x1F600,0x1F602,0x1F60D,0x1F44D,0x1F385,0x1F384,
0x2B50,0x1F381,0x26C4,0x1F514,0x2744,0x1F389,0x1F98C,0x1F436,0x1F431,0x1F36A];
const emo=document.getElementById('emo');
E.forEach(cp=>{const b=document.createElement('button');b.className='e';b.textContent=String.fromCodePoint(cp);
b.onclick=()=>{txt.value+=b.textContent};emo.appendChild(b)});
document.getElementById('env').onclick=()=>{enviar(txt.value,0);txt.value=''};
txt.addEventListener('keydown',e=>{if(e.key==='Enter'){enviar(txt.value,0);txt.value=''}});
document.getElementById('mic').onclick=()=>{
const SR=window.SpeechRecognition||window.webkitSpeechRecognition;
const teclado=()=>{txt.focus();aviso('Toca el microfono del teclado y habla. Luego pulsa MOSTRAR')};
if(!SR||!window.isSecureContext){teclado();return}
try{const r=new SR();r.lang='es-ES';r.onresult=e=>{txt.value=e.results[0][0].transcript;aviso('Has dicho: '+txt.value)};
r.onerror=teclado;r.start();aviso('Te escucho...')}catch(e){teclado()}};
</script></body></html>)HTML";

// Atiende la WiFi mientras espera, para que el móvil no tenga que esperar a que acabe el fotograma
void atenderRed() {
  esp_task_wdt_reset();                         // "sigo vivo" para el vigilante
  dns.processNextRequest();
  servidor.handleClient();
}

// Vigilante: si el programa se cuelga más de 15 s, el ESP32 se reinicia solo
void activarVigilante() {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  esp_task_wdt_config_t cfg = { .timeout_ms = 15000, .idle_core_mask = 0, .trigger_panic = true };
  esp_task_wdt_reconfigure(&cfg);
#else
  esp_task_wdt_init(15, true);
#endif
  esp_task_wdt_add(NULL);
}

void esperarAtendiendo(uint32_t ms) {
  uint32_t fin = millis() + ms;
  do { atenderRed(); delay(1); } while ((int32_t)(fin - millis()) > 0);
}

int canalWifi = 1;

void configurarWeb() {
  // Elegir el canal más libre (1, 6 u 11) según las redes WiFi de alrededor
  WiFi.mode(WIFI_STA);
  int n = WiFi.scanNetworks();
  long ocupacion[3] = { 0, 0, 0 };
  const int canales[3] = { 1, 6, 11 };
  for (int i = 0; i < n; i++) {
    int ch = WiFi.channel(i), fuerza = 100 + WiFi.RSSI(i);   // redes más fuertes molestan más
    for (int k = 0; k < 3; k++)
      if (abs(ch - canales[k]) <= 2) ocupacion[k] += max(fuerza, 1);
  }
  WiFi.scanDelete();
  int mejor = 0;
  for (int k = 1; k < 3; k++) if (ocupacion[k] < ocupacion[mejor]) mejor = k;
  canalWifi = canales[mejor];

  WiFi.mode(WIFI_AP);
  WiFi.softAP(WIFI_NOMBRE, WIFI_CLAVE, canalWifi, 0, 4);
  WiFi.setSleep(false);                         // sin ahorro de energía: responde más rápido
  WiFi.setTxPower(WIFI_POWER_19_5dBm);          // potencia máxima
  dns.start(53, "*", WiFi.softAPIP());          // portal cautivo: la web se abre sola en el móvil

  servidor.on("/", []() {
    // La página va tal cual desde la flash (sin copiarla a RAM). Lleva fijo el tamaño
    // de la zona de escenas (192x64): si cambias el montaje, cambia esos números en PAGINA.
    servidor.send_P(200, "text/html", PAGINA);
  });
  servidor.on("/msg", []() {
    mostrarMensaje(servidor.arg("t"), servidor.arg("c").toInt(), servidor.arg("i").toInt());
    servidor.send(200, "text/plain", "ok");
  });
  servidor.on("/foto", HTTP_POST, []() { servidor.send(200, "text/plain", hayFoto ? "ok" : "error"); }, subidaFoto);
  servidor.on("/frame", HTTP_POST, []() { servidor.send(200, "text/plain", "ok"); }, subidaFrame);
  servidor.on("/frame_fin", []() { videoActivo = false; servidor.send(200, "text/plain", "ok"); });
  servidor.on("/brillo", []() {
    brillo = constrain(servidor.arg("v").toInt(), 5, BRILLO_MAX);
    servidor.send(200, "text/plain", "ok");
  });
  servidor.on("/escena", []() {
    escenaFija = constrain(servidor.arg("n").toInt(), -1, hayFoto ? 5 : 4);
    cambioPantalla = true;
    servidor.send(200, "text/plain", "ok");
  });
  servidor.on("/estado", []() {
    char json[80];
    snprintf(json, sizeof(json), "{\"escena\":%d,\"foto\":%d,\"canal\":%d,\"brillo\":%d}", escenaFija, hayFoto ? 1 : 0, canalWifi, brillo);
    servidor.send(200, "application/json", json);
  });
  // Comprobaciones de "¿hay internet?" de Android, iPhone y Windows: redirigir para que salte la página
  const char *sondas[] = { "/generate_204", "/gen_204", "/hotspot-detect.html", "/library/test/success.html",
                           "/connecttest.txt", "/ncsi.txt", "/redirect", "/canonical.html", "/success.txt" };
  for (const char *u : sondas)
    servidor.on(u, []() {
      servidor.sendHeader("Location", "http://192.168.4.1/", true);
      servidor.sendHeader("Cache-Control", "no-cache");
      servidor.send(302, "text/plain", "");
    });
  servidor.onNotFound([]() {
    servidor.sendHeader("Location", "http://" + WiFi.softAPIP().toString() + "/");
    servidor.send(302, "text/plain", "");
  });
  servidor.begin();
}

// ================== ESCENA 1: ÁRBOL ==================
void escenaArbol() {
  lienzo->fillScreen(0);
  dibujarTexto();
  lienzo->fillRect(0, 0, arbolAncho() - 2, H, 0);   // el texto desaparece justo al llegar al árbol
  dibujarArbol();
  dibujarRegalos();
  scrollX--;
  int anchoTexto = strlen(MENSAJE) * 12;
  if (scrollX < -anchoTexto) scrollX = W;
}

// ================== GESTOR DE PASES ==================
const int NUM_ESCENAS = 6;      // la 6ª (foto) solo entra si se ha subido una
const uint32_t DURACION[NUM_ESCENAS] = { 20000, 14000, 15000, 16000, 16000, 12000 };   // ms de cada pase
int escena = 0;
uint32_t inicioEscena = 0;

// Pinta un píxel del montaje completo (192x96) en el panel físico que le toca
void pixelMontaje(int x, int y, uint16_t c) {
  if (ROTAR_180) { x = W - 1 - x; y = H_TOTAL - 1 - y; }
  int f = y / PANEL_RES_Y, col = x / PANEL_RES_X;
  int lx = x % PANEL_RES_X, ly = y % PANEL_RES_Y;
  if (FILA_GIRADA[f]) { lx = PANEL_RES_X - 1 - lx; ly = PANEL_RES_Y - 1 - ly; }
  dma_display->drawPixel((MAPA[f][col] - 1) * PANEL_RES_X + lx, ly, c);
}

// ---- Cartel de arriba: cielo con nieve, texto que pasa y guirnalda de luces ----
const char *TEXTO_CARTEL = "FELIZ NAVIDAD ASPE  *  FELIZ 2027  *  ";
struct CopoCartel { float x, y, vel; };
const int N_COPOS_CARTEL = 30;
CopoCartel coposCartel[N_COPOS_CARTEL];
int16_t scrollCartel = 0;

void dibujarCartel() {
  cartel->fillScreen(0);
  for (int y = 0; y < BANNER_H - 4; y++)                    // cielo nocturno degradado
    cartel->drawFastHLine(0, y, W, rgb(0, 0, 10 + y / 2));
  for (int i = 0; i < N_COPOS_CARTEL; i++) {               // nieve
    CopoCartel &c = coposCartel[i];
    c.y += c.vel;
    if (c.y > BANNER_H - 4) { c.y = 0; c.x = random(W); }
    cartel->drawPixel((int)c.x, (int)c.y, rgb(200, 200, 230));
  }
  int largo = strlen(TEXTO_CARTEL);                       // texto en colores, 12x16
  cartel->setTextSize(2);
  cartel->setTextWrap(false);
  for (int k = 0; k < largo; k++) {
    int x = scrollCartel + k * 12;
    if (x < -12 || x > W) continue;
    cartel->setTextColor(arcoiris((k * 18 + frame * 2) & 255));
    cartel->setCursor(x, 6);
    cartel->print(TEXTO_CARTEL[k]);
  }
  if (frame % 2 == 0) scrollCartel--;
  if (scrollCartel < -largo * 12) scrollCartel = 0;
  cartel->drawFastHLine(0, BANNER_H - 4, W, rgb(0, 70, 0));   // cable de la guirnalda
  for (int x = 4, i = 0; x < W; x += 8, i++) {             // bombillas que parpadean
    if (((frame / 12) + i) % 3 == 0) continue;
    cartel->fillRect(x, BANNER_H - 3, 2, 2, PALETA[i % 5]);
  }
}

void volcarAlPanel() {
  dibujarCartel();
  uint16_t *arriba = cartel->getBuffer();
  uint16_t *abajo = lienzo->getBuffer();
  for (int y = 0; y < H_TOTAL; y++)
    for (int x = 0; x < W; x++)
      pixelMontaje(x, y, y < BANNER_H ? arriba[y * W + x] : abajo[(y - BANNER_H) * W + x]);
}

void setup() {
  Serial.begin(115200);
  // Orden importante con 9 paneles: primero lienzos y WiFi, y al final la memoria del panel,
  // que se adapta (menos bits de color) a lo que quede libre.
  lienzo = new GFXcanvas16(W, H);
  cartel = new GFXcanvas16(W, BANNER_H);
  LittleFS.begin(true);          // la primera vez formatea la memoria
  configurarWeb();
  Serial.printf("WiFi lista. Memoria libre: %u bytes\n", ESP.getFreeHeap());

  HUB75_I2S_CFG mxconfig(PANEL_RES_X, PANEL_RES_Y, PANEL_CHAIN);
  // Si tu cableado no usa los pines por defecto, ajústalos aquí:
  // mxconfig.gpio.r1 = 25; mxconfig.gpio.g1 = 26; mxconfig.gpio.b1 = 27;
  // mxconfig.gpio.r2 = 14; mxconfig.gpio.g2 = 12; mxconfig.gpio.b2 = 13;
  // mxconfig.gpio.a = 23; mxconfig.gpio.b = 19; mxconfig.gpio.c = 5; mxconfig.gpio.d = 17;
  // mxconfig.gpio.lat = 4; mxconfig.gpio.oe = 15; mxconfig.gpio.clk = 16;
  mxconfig.gpio.e = PIN_E;
  mxconfig.clkphase = CLK_FASE;
  mxconfig.latch_blanking = LAT_BLANKING;
  mxconfig.i2sspeed = VELOCIDAD_RELOJ;
  for (int bits = PROFUNDIDAD_COLOR; bits >= 3; bits--) {   // si no cabe, menos bits de color
    mxconfig.setPixelColorDepthBits(bits);
    dma_display = new MatrixPanel_I2S_DMA(mxconfig);
    if (dma_display->begin()) { Serial.printf("Panel listo con %d bits de color\n", bits); break; }
    delete dma_display;
    dma_display = nullptr;
  }
  if (!dma_display) { Serial.println("Sin memoria para los paneles"); while (true) { dns.processNextRequest(); servidor.handleClient(); delay(5); } }
  dma_display->setBrightness8(brillo);
  dma_display->clearScreen();

  cartel->cp437(true);
  for (int i = 0; i < N_COPOS_CARTEL; i++)
    coposCartel[i] = { (float)random(W), (float)random(BANNER_H - 4), random(10, 40) / 100.0f };
  if (ESTRECHO) {                                 // disposición compacta para paneles de 128
    int casas[3][3] = { {4, 24, 14}, {50, 20, 11}, {92, 30, 16} };
    int pinos[3][2] = { {38, 16}, {78, 14}, {200, 0} };
    memcpy(CASAS, casas, sizeof(casas));
    memcpy(PINOS, pinos, sizeof(pinos));
    CHX = 34; FX0 = CHX + 12;
    VX0 = 3; VW = 26;
  }

  randomSeed(esp_random());
  for (int i = 0; i < N_COPOS; i++) {
    copos[i] = { (float)random(W), (float)random(H), random(15, 70) / 100.0f,
                 (uint8_t)random(120, 255) };
  }
  for (int i = 0; i < N_ESTRELLAS; i++)
    estrellas[i] = { (int16_t)random(W), (int16_t)random(28), random(0, 628) / 100.0f };
  for (int i = 0; i < N_HUMO; i++) humo[i].vida = random(0, 60);
  for (int i = 0; i < 14; i++)
    copoVentana[i] = { (float)(VX0 + random(VW)), (float)(VY0 + random(VH)), random(15, 50) / 100.0f };
  lienzo->cp437(true);
  cargarFoto();
  Serial.printf("Memoria libre al final: %u bytes\n", ESP.getFreeHeap());
  activarVigilante();
  prepararBolas();
  scrollX = W;
  inicioEscena = millis();
}

// Prueba de paneles: cada panel de un color con su número en la cadena (1 = el que va al ESP32).
// Se pinta directamente por orden de cable, sin el mapa virtual, para ver qué recibe cada panel.
GFXcanvas16 *lienzoModulo = nullptr;

void patronPrueba() {
  // Cada panel muestra su posición en orden de lectura (1 2 3 / 4 5 6 / 7 8 9),
  // con un color distinto y una flecha hacia arriba. Si todo cuadra, MAPA y FILA_GIRADA están bien.
  const uint16_t col[9] = { rgb(255,0,0), rgb(0,255,0), rgb(0,0,255), rgb(255,255,0), rgb(0,255,255),
                            rgb(255,0,255), rgb(255,255,255), rgb(255,100,0), rgb(255,80,150) };
  for (int f = 0; f < FILAS; f++)
    for (int c = 0; c < COLUMNAS; c++) {
      int n = f * COLUMNAS + c;
      GFXcanvas16 *dst = f == 0 ? cartel : lienzo;
      int y0 = f == 0 ? 0 : (f - 1) * PANEL_RES_Y, x0 = c * PANEL_RES_X;
      dst->fillRect(x0, y0, PANEL_RES_X, PANEL_RES_Y, 0);
      dst->drawRect(x0, y0, PANEL_RES_X, PANEL_RES_Y, col[n]);
      dst->setTextSize(3);
      dst->setTextColor(col[n]);
      dst->setCursor(x0 + 23, y0 + 6);
      dst->print((char)('1' + n));
      dst->fillTriangle(x0 + 8, y0 + 4, x0 + 4, y0 + 10, x0 + 12, y0 + 10, col[n]);   // flecha arriba
    }
  uint16_t *arriba = cartel->getBuffer(), *abajo = lienzo->getBuffer();
  for (int y = 0; y < H_TOTAL; y++)
    for (int x = 0; x < W; x++)
      pixelMontaje(x, y, y < BANNER_H ? arriba[y * W + x] : abajo[(y - BANNER_H) * W + x]);
}

void loop() {
  atenderRed();
  if (MODO_PRUEBA) {
    dma_display->setBrightness8(40);
    patronPrueba();
    esperarAtendiendo(200);
    return;
  }

  if (videoActivo) {
    if (millis() - ultimoFrameVideo < 2500) {     // el lienzo ya tiene el último fotograma
      dma_display->setBrightness8(brillo);
      volcarAlPanel();
      atenderRed();
      return;
    }
    videoActivo = false;
    inicioEscena = millis();
  }

  if (mostrandoMensaje) {
    dma_display->setBrightness8(brillo);
    pantallaMensaje();
    if (!mostrandoMensaje) inicioEscena = millis();   // al acabar, el pase empieza de nuevo
    moverNieve();
    volcarAlPanel();
    frame++;
    esperarAtendiendo(15);
    return;
  }

  if (cambioPantalla) {                          // elegida desde el móvil
    cambioPantalla = false;
    if (escenaFija >= 0) escena = escenaFija;
    inicioEscena = millis();
    scrollX = W;
    fundirEntrada = true;
  }

  uint32_t t = millis() - inicioEscena;
  if (t > DURACION[escena]) {
    if (escenaFija < 0) escena = (escena + 1) % (hayFoto ? NUM_ESCENAS : NUM_ESCENAS - 1);   // modo bucle: siguiente pase
    else fundirEntrada = false;                                 // pantalla fija: vuelve a empezar sin fundido
    inicioEscena = millis();
    t = 0;
    if (escena == 0) scrollX = W;
  }

  // Fundido suave entre pases (en pantalla fija solo al elegirla)
  uint32_t d = DURACION[escena];
  int b = brillo;
  bool fundir = escenaFija < 0 || fundirEntrada;
  if (fundir && t < 600)                      b = brillo * t / 600;
  else if (escenaFija < 0 && t > d - 600)     b = brillo * (d - t) / 600;
  dma_display->setBrightness8(max(1, b));

  switch (escena) {
    case 0: escenaArbol();      break;
    case 1: escenaPapaNoel(t);  break;
    case 2: escenaMunieco(t);   break;
    case 3: escenaChimenea(t);  break;
    case 4: escenaFuegos(t);    break;
    case 5: escenaFoto();       break;
  }
  if (escena == 0 || escena == 1 || escena == 2) moverNieve();   // nieve solo en las escenas de exterior
  atenderRed();
  volcarAlPanel();

  frame++;
  esperarAtendiendo(20);
}
