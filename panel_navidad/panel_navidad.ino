// Escena navideña para panel HUB75 (módulos P5 64x32) con ESP32
// Librerías (Arduino IDE > Gestor de librerías):
//   - "ESP32 HUB75 LED MATRIX PANEL DMA Display" (mrcodetastic), versión 3.0.11
//   - "Adafruit GFX Library"
// Pines: los de por defecto de la librería (R1=25 G1=26 B1=27 R2=14 G2=12 B2=13
//        A=23 B=19 C=5 D=17 LAT=4 OE=15 CLK=16), que coinciden con tu cableado.

#include <ESP32-HUB75-MatrixPanel-I2S-DMA.h>
#include <ESP32-VirtualMatrixPanel-I2S-DMA.h>
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <Preferences.h>

// ---------- AJUSTES DEL PANEL ----------
#define PANEL_RES_X 64      // ancho de cada módulo
#define PANEL_RES_Y 32      // alto de cada módulo
#define NUM_ROWS    2       // módulos en vertical
#define NUM_COLS    3       // módulos en horizontal
#define CHAIN_TYPE  CHAIN_TOP_RIGHT_DOWN   // prueba otras si la imagen sale descolocada:
                                           // CHAIN_TOP_LEFT_DOWN, CHAIN_BOTTOM_LEFT_UP,
                                           // CHAIN_BOTTOM_RIGHT_UP (y variantes _ZZ)
#define ROTAR_180   true    // true si el panel está montado boca abajo
#define BRILLO      70      // 0-255. Bajo = menos consumo y menos calor

const char *MENSAJE = "FELIZ NAVIDAD, ASPE!  ";
const char *NOMBRE  = "ASPE";

// WiFi propia del panel para el juego (el móvil se conecta a ella)
const char *WIFI_NOMBRE = "Panel de Navidad";
const char *WIFI_CLAVE  = "aspe2026";        // mínimo 8 caracteres
// ---------------------------------------

#define PANEL_CHAIN (NUM_ROWS * NUM_COLS)

// Tipos usados como parámetros (deben ir antes de las funciones por el preprocesador de Arduino)
struct Rey { uint16_t manto, piel, barba; };
struct Cosa { float x, y, v; uint8_t tipo; bool activa; };   // tipo: 0-3 regalo, 4 carbón, 5 estrella

const int W = PANEL_RES_X * NUM_COLS;
const int H = PANEL_RES_Y * NUM_ROWS;

MatrixPanel_I2S_DMA *dma_display = nullptr;
VirtualMatrixPanel  *panel = nullptr;
GFXcanvas16         *lienzo = nullptr;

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
    int tam = 3;                                 // 18 x 24 px por letra
    int ancho = strlen(NOMBRE) * 6 * tam;
    int zona0 = arbolAncho() + 20;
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
      int xs[] = { 8 + 26 - 6, 62 + 20 - 6, 120 + 30 - 6 };
      int ws[] = { 26, 20, 30 };
      int hs[] = { 14, 11, 16 };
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

  dibujarCasa(8, 26, 14, rgb(150, 80, 40));
  dibujarPino(48, 20);
  dibujarCasa(62, 20, 11, rgb(70, 70, 130));
  dibujarPino(100, 16);
  dibujarCasa(120, 30, 16, rgb(140, 40, 40));
  dibujarPino(166, 22);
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
  dibujarMunieco(30, t);

  const char *lineas[] = { "FELICES", "FIESTAS" };
  int ys[] = { 16, 38 };
  lienzo->setTextSize(2);
  for (int k = 0; k < 2; k++) {
    int x0 = 60 + (W - 60 - (int)strlen(lineas[k]) * 12) / 2;
    for (int i = 0; lineas[k][i]; i++) {
      bool rojo = ((i + k + t / 500) % 2) == 0;
      lienzo->setTextColor(rojo ? rgb(220, 0, 0) : rgb(0, 180, 40));
      lienzo->setCursor(x0 + i * 12, ys[k]);
      lienzo->print(lineas[k][i]);
    }
  }
  for (int i = 0; i < 3; i++)                                  // destellos
    lienzo->drawPixel(random(64, W), random(10, 56), rgb(255, 255, 200));
}


// ================== ESCENA 4: CHIMENEA ==================
const int FX0 = 72, FY0 = 36, FW = 48, FH = 25;     // hueco del fuego
uint8_t calor[FH + 2][FW];

struct CopoVentana { float x, y, v; };
CopoVentana copoVentana[14];
const int VX0 = 10, VY0 = 12, VW = 34, VH = 30;     // ventana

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
  uint16_t c = rojo ? rgb(200, 0, 0) : rgb(0, 140, 40);
  lienzo->fillRect(x, 16, 9, 3, rgb(240, 240, 240));      // puño blanco
  lienzo->fillRect(x + 1, 19, 7, 8, c);                   // pierna
  lienzo->fillRect(x + 1, 26, 10, 4, c);                  // pie
  lienzo->drawPixel(x + 10, 26, 0);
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
  lienzo->fillRect(60, 16, 72, H - 19, rgb(120, 40, 25));
  for (int y = 16; y < H - 3; y += 4) {
    lienzo->drawFastHLine(60, y, 72, rgb(70, 25, 15));
    int desfase = ((y / 4) % 2) * 4;
    for (int x = 60 + desfase; x < 132; x += 8) lienzo->drawFastVLine(x, y, 4, rgb(70, 25, 15));
  }
  lienzo->fillRect(56, 12, 80, 4, rgb(100, 55, 20));      // repisa
  lienzo->drawFastHLine(56, 12, 80, rgb(150, 90, 40));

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
    dibujarCalcetin(64 + i * 17, NOMBRE[i], i % 2 == 0);

  // Velas en la repisa
  int velas[] = { 60, 130 };
  for (int k = 0; k < 2; k++) {
    lienzo->fillRect(velas[k], 7, 2, 5, rgb(240, 240, 230));
    lienzo->drawPixel(velas[k], 5 + random(0, 2), rgb(255, 200, 0));
    lienzo->drawPixel(velas[k] + random(0, 2), 6, rgb(255, 120, 0));
  }

  // Abeto con luces a la derecha
  dibujarPino(166, 44);
  for (int i = 0; i < 9; i++) {
    int ly = H - 8 - i * 4, lx = 166 + ((i % 2) ? -1 : 1) * (2 + (H - 3 - ly) / 6 * 0 + i % 3 * 3);
    if (((i + frame / 8) % 3) != 0) lienzo->drawPixel(lx, ly, PALETA[i % 5]);
  }
  lienzo->fillRect(0, H - 3, W, 3, rgb(70, 40, 20));      // suelo de madera
}

// ================== ESCENA 5: REYES MAGOS ==================
const char *CAMELLO_A[] = {
".......YyY...............",
"......YSSSY..............",
".......SkS...............",
".......BBB...............",
"......MMMMM...........cc.",
".....MMMMMMM.........cCCk",
".....MMMMMMM.........CCCC",
"....RRMMMMMRR........CC..",
"...CRRRRRRRRRC.......CC..",
"..CCCCCCCCCCCCC.....CC...",
".CCCCCCCCCCCCCCC...CC....",
".CCCCCCCCCCCCCCCCCCCC....",
"cCCCCCCCCCCCCCCCCCC......",
"..CCCCCCCCCCCCCCCC.......",
"...C..C.......C..C.......",
"...C..C.......C..C.......",
"...C..C.......C..C.......",
"..cc.cc......cc.cc.......",
};
const char *CAMELLO_B[] = {
".......YyY...............",
"......YSSSY..............",
".......SkS...............",
".......BBB...............",
"......MMMMM...........cc.",
".....MMMMMMM.........cCCk",
".....MMMMMMM.........CCCC",
"....RRMMMMMRR........CC..",
"...CRRRRRRRRRC.......CC..",
"..CCCCCCCCCCCCC.....CC...",
".CCCCCCCCCCCCCCC...CC....",
".CCCCCCCCCCCCCCCCCCCC....",
"cCCCCCCCCCCCCCCCCCC......",
"..CCCCCCCCCCCCCCCC.......",
"..C....C.....C....C......",
"..C....C.....C....C......",
".C......C...C......C.....",
"cc......cc.cc......cc....",
};

Rey REYES[3];

void dibujarCamello(const char *const *filas, int x, int y, const Rey &r) {
  for (int j = 0; j < 18; j++)
    for (int i = 0; filas[j][i]; i++) {
      char ch = filas[j][i];
      uint16_t c;
      switch (ch) {
        case '.': continue;
        case 'Y': c = rgb(255, 200, 0); break;
        case 'y': c = rgb(255, 0, 0); break;
        case 'k': c = 0; break;
        case 'R': c = rgb(180, 0, 0); break;
        case 'C': c = rgb(190, 140, 70); break;
        case 'c': c = rgb(130, 90, 40); break;
        case 'M': c = r.manto; break;
        case 'S': c = r.piel; break;
        case 'B': c = r.barba; break;
        default:  c = 0;
      }
      lienzo->drawPixel(x + i, y + j, c);
    }
}

void escenaReyes(uint32_t t) {
  lienzo->fillScreen(CIELO);
  for (int i = 0; i < N_ESTRELLAS; i++) {
    float b = 0.55 + 0.45 * sin(frame * 0.08 + estrellas[i].fase);
    uint8_t v = 50 + 150 * b;
    lienzo->drawPixel(estrellas[i].x, estrellas[i].y, rgb(v, v, v));
  }

  // Estrella de Belén con su estela
  int ex = W - 22, ey = 9;
  for (int i = 1; i < 26; i++) {
    uint8_t v = 230 - i * 8;
    lienzo->drawPixel(ex - i, ey + i / 3, rgb(v, v * 9 / 10, v / 2));
    if (random(3) == 0) lienzo->drawPixel(ex - i, ey + i / 3 + random(-1, 2), rgb(v / 2, v / 2, v / 3));
  }
  int rayo = 3 + (frame / 6) % 2;
  uint16_t oro = rgb(255, 240, 160);
  lienzo->drawFastHLine(ex - rayo, ey, 2 * rayo + 1, oro);
  lienzo->drawFastVLine(ex, ey - rayo, 2 * rayo + 1, oro);
  lienzo->drawLine(ex - 2, ey - 2, ex + 2, ey + 2, oro);
  lienzo->drawLine(ex - 2, ey + 2, ex + 2, ey - 2, oro);
  lienzo->fillCircle(ex, ey, 1, rgb(255, 255, 255));

  // Dunas
  for (int x = 0; x < W; x++) {
    int y1 = H - 10 + (int)(3 * sin(x * 0.045 + 1.0));
    int y2 = H - 5 + (int)(2 * sin(x * 0.08));
    lienzo->drawFastVLine(x, y1, H - y1, rgb(110, 75, 35));
    lienzo->drawFastVLine(x, y2, H - y2, rgb(150, 105, 50));
  }

  // Palmera
  int px = 22, pb = H - 8;
  for (int i = 0; i < 22; i++) lienzo->drawPixel(px + i / 7, pb - i, rgb(110, 70, 30));
  int cx = px + 3, cy = pb - 22;
  uint16_t hoja = rgb(0, 120, 30);
  lienzo->drawLine(cx, cy, cx - 9, cy + 4, hoja);  lienzo->drawLine(cx, cy, cx + 9, cy + 4, hoja);
  lienzo->drawLine(cx, cy, cx - 7, cy - 3, hoja);  lienzo->drawLine(cx, cy, cx + 7, cy - 3, hoja);
  lienzo->drawLine(cx, cy, cx - 4, cy + 7, hoja);  lienzo->drawLine(cx, cy, cx + 4, cy + 7, hoja);

  // Los tres Reyes en caravana hacia la estrella
  int base = -110 + (int)(t * 0.019f);
  bool paso = (frame / 7) % 2;
  for (int k = 0; k < 3; k++) {
    int x = base + (2 - k) * 34;
    int y = H - 24 + ((paso + k) % 2);
    dibujarCamello(((paso + k) % 2) ? CAMELLO_A : CAMELLO_B, x, y, REYES[k]);
  }

  lienzo->setTextSize(1);
  lienzo->setTextColor(rgb(255, 210, 80));
  lienzo->setCursor(4, 3);
  lienzo->print("YA VIENEN LOS REYES!");
}

// ================== JUEGO: ATRAPA LOS REGALOS ==================
WebServer servidor(80);
DNSServer dns;
Preferences prefs;

enum ModoJuego { ESPERANDO, JUGANDO, FIN };
ModoJuego modo = ESPERANDO;
int direccion = 0;            // -1 izquierda, 0 quieto, 1 derecha
uint32_t ultimaOrden = 0, ultimaActividad = 0, finJuego = 0, inicioJuego = 0;
float trineoX;
int puntos = 0, vidas = 3, record = 0;
bool nuevoRecord = false;

const int MAX_COSAS = 10;
Cosa cosas[MAX_COSAS];
uint32_t proximaCosa = 0;

struct Chispa { float x, y, vx, vy; uint8_t vida; uint16_t color; };
const int MAX_CHISPAS = 30;
Chispa chispas[MAX_CHISPAS];

const uint16_t COLOR_REGALO[] = { rgb(220, 0, 0), rgb(0, 110, 255), rgb(0, 170, 50), rgb(200, 0, 200) };

void lanzarChispas(int x, int y, uint16_t color) {
  int n = 0;
  for (int i = 0; i < MAX_CHISPAS && n < 10; i++)
    if (chispas[i].vida == 0) {
      chispas[i] = { (float)x, (float)y, random(-15, 16) / 10.0f, random(-25, -5) / 10.0f,
                     (uint8_t)random(10, 20), color };
      n++;
    }
}

void empezarJuego() {
  modo = JUGANDO;
  puntos = 0; vidas = 3; nuevoRecord = false;
  trineoX = W / 2 - 12;
  for (int i = 0; i < MAX_COSAS; i++) cosas[i].activa = false;
  inicioJuego = millis();
  proximaCosa = millis() + 800;
  ultimaActividad = millis();
}

void terminarJuego() {
  modo = FIN;
  finJuego = millis();
  if (puntos > record) { record = puntos; nuevoRecord = true; prefs.putInt("record", record); }
}

void soltarCosa() {
  for (int i = 0; i < MAX_COSAS; i++) {
    if (cosas[i].activa) continue;
    float nivel = min(2.5f, (millis() - inicioJuego) / 30000.0f);   // se acelera con el tiempo
    int r = random(100);
    uint8_t tipo = r < 15 + nivel * 6 ? 4 : (r > 95 ? 5 : random(4));
    cosas[i] = { (float)random(4, W - 10), -6.0f, 0.35f + nivel * 0.25f + random(0, 20) / 100.0f, tipo, true };
    break;
  }
}

void dibujarCosa(const Cosa &c) {
  int x = (int)c.x, y = (int)c.y;
  if (c.tipo == 4) {                                      // carbón
    lienzo->fillRect(x + 1, y, 4, 6, rgb(45, 45, 50));
    lienzo->fillRect(x, y + 1, 6, 4, rgb(45, 45, 50));
    lienzo->drawPixel(x + 2, y + 2, rgb(120, 20, 0));
    lienzo->drawPixel(x + 4, y + 3, rgb(90, 15, 0));
  } else if (c.tipo == 5) {                               // estrella dorada
    uint16_t o = (frame / 3) % 2 ? rgb(255, 220, 0) : rgb(255, 255, 160);
    lienzo->drawFastHLine(x, y + 2, 6, o);
    lienzo->drawFastVLine(x + 2, y, 6, o);
    lienzo->drawFastVLine(x + 3, y, 6, o);
    lienzo->fillRect(x + 1, y + 1, 4, 4, o);
  } else {                                                // regalo
    lienzo->fillRect(x, y, 6, 6, COLOR_REGALO[c.tipo]);
    lienzo->drawFastVLine(x + 2, y, 6, rgb(255, 210, 0));
    lienzo->drawFastHLine(x, y + 2, 6, rgb(255, 210, 0));
    lienzo->drawPixel(x + 1, y - 1, rgb(255, 210, 0));
    lienzo->drawPixel(x + 4, y - 1, rgb(255, 210, 0));
  }
}

void dibujarCorazon(int x, int y, bool lleno) {
  uint16_t c = lleno ? rgb(255, 0, 40) : rgb(60, 0, 10);
  lienzo->fillRect(x, y + 1, 7, 2, c);
  lienzo->fillRect(x + 1, y, 2, 1, c);
  lienzo->fillRect(x + 4, y, 2, 1, c);
  lienzo->fillRect(x + 1, y + 3, 5, 1, c);
  lienzo->fillRect(x + 2, y + 4, 3, 1, c);
  lienzo->drawPixel(x + 3, y + 5, c);
}

void textoCentrado(const char *txt, int y, int tam, uint16_t color) {
  lienzo->setTextSize(tam);
  lienzo->setTextColor(color);
  lienzo->setCursor((W - (int)strlen(txt) * 6 * tam) / 2, y);
  lienzo->print(txt);
}

void pantallaJuego() {
  lienzo->fillScreen(CIELO);
  for (int i = 0; i < N_ESTRELLAS; i++) lienzo->drawPixel(estrellas[i].x, estrellas[i].y, rgb(90, 90, 100));

  if (modo == JUGANDO) {
    // Mover el trineo
    if (millis() - ultimaOrden > 700) direccion = 0;     // seguridad si se pierde la orden
    trineoX = constrain(trineoX + direccion * 2.2f, -2.0f, (float)(W - 23));
    int ty = H - 3 - 14;

    // Soltar y mover cosas
    if (millis() > proximaCosa) {
      soltarCosa();
      float nivel = min(2.5f, (millis() - inicioJuego) / 30000.0f);
      proximaCosa = millis() + 1100 - (int)(nivel * 250) + random(0, 400);
    }
    for (int i = 0; i < MAX_COSAS; i++) {
      Cosa &c = cosas[i];
      if (!c.activa) continue;
      c.y += c.v;
      bool dentroX = c.x + 5 >= trineoX + 2 && c.x <= trineoX + 21;
      if (dentroX && c.y + 5 >= ty + 6 && c.y <= ty + 9) {          // ¡atrapado!
        c.activa = false;
        if (c.tipo == 4) { vidas--; lanzarChispas(c.x + 3, ty + 6, rgb(90, 90, 90)); if (vidas <= 0) terminarJuego(); }
        else if (c.tipo == 5) { puntos += 5; lanzarChispas(c.x + 3, ty + 6, rgb(255, 220, 0)); }
        else { puntos++; lanzarChispas(c.x + 3, ty + 6, COLOR_REGALO[c.tipo]); }
      } else if (c.y > H - 3) {                                      // se cayó al suelo
        c.activa = false;
        if (c.tipo < 4) { vidas--; if (vidas <= 0) terminarJuego(); }
      }
    }
    for (int i = 0; i < MAX_COSAS; i++) if (cosas[i].activa) dibujarCosa(cosas[i]);
    dibujarSprite(SANTA, 14, (int)trineoX, ty);
  }

  // Chispas
  for (int i = 0; i < MAX_CHISPAS; i++) {
    Chispa &p = chispas[i];
    if (!p.vida) continue;
    p.x += p.vx; p.y += p.vy; p.vy += 0.15; p.vida--;
    lienzo->drawPixel((int)p.x, (int)p.y, p.color);
  }
  lienzo->fillRect(0, H - 3, W, 3, rgb(170, 170, 190));

  char buf[32];
  if (modo == JUGANDO) {
    snprintf(buf, sizeof(buf), "PUNTOS %d", puntos);
    lienzo->setTextSize(1);
    lienzo->setTextColor(rgb(255, 255, 255));
    lienzo->setCursor(2, 2);
    lienzo->print(buf);
    for (int i = 0; i < 3; i++) dibujarCorazon(W - 26 + i * 8, 2, i < vidas);
  } else if (modo == ESPERANDO) {
    textoCentrado("ATRAPA LOS REGALOS", 10, 1, rgb(255, 210, 80));
    textoCentrado("PULSA JUGAR", 26, 2, arcoiris(frame * 4));
    textoCentrado("EN EL MOVIL", 46, 1, rgb(200, 200, 220));
  } else {
    textoCentrado("FIN DEL JUEGO", 4, 2, rgb(255, 60, 60));
    snprintf(buf, sizeof(buf), "PUNTOS: %d", puntos);
    textoCentrado(buf, 26, 2, rgb(255, 255, 255));
    if (nuevoRecord) textoCentrado("NUEVO RECORD!", 48, 1, arcoiris(frame * 6));
    else { snprintf(buf, sizeof(buf), "RECORD: %d", record); textoCentrado(buf, 48, 1, rgb(255, 210, 80)); }
    if (frame % 4 == 0) lanzarChispas(random(20, W - 20), random(10, 40), PALETA[random(5)]);
  }
}

// ---------- Página web del mando ----------
const char PAGINA[] PROGMEM = R"HTML(<!DOCTYPE html><html lang="es"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,user-scalable=no">
<title>Panel de Navidad</title><style>
body{margin:0;font-family:sans-serif;background:#0b1a2e;color:#fff;text-align:center;user-select:none;-webkit-user-select:none;touch-action:none}
h1{font-size:22px;margin:14px 0 4px;color:#ffd24d}#info{font-size:18px;margin:6px 0 14px}
#jugar{font-size:24px;padding:14px 40px;border:0;border-radius:12px;background:#1fa34a;color:#fff}
.fila{display:flex;gap:12px;padding:16px}.b{flex:1;height:42vh;font-size:64px;border:0;border-radius:18px;background:#c62828;color:#fff}
.b:active{background:#ff5252}</style></head><body>
<h1>Atrapa los regalos</h1><div id="info">Conectando...</div>
<button id="jugar">JUGAR</button>
<div class="fila"><button class="b" id="izq">&#9664;</button><button class="b" id="der">&#9654;</button></div>
<script>
let dir=0,t=null;
function enviar(d){fetch('/c?d='+d).catch(()=>{})}
function pulsar(d){dir=d;enviar(d);clearInterval(t);t=setInterval(()=>enviar(dir),300)}
function soltar(){dir=0;clearInterval(t);enviar(0)}
for(const [id,d] of [['izq',-1],['der',1]]){const b=document.getElementById(id);
b.addEventListener('touchstart',e=>{e.preventDefault();pulsar(d)});b.addEventListener('touchend',e=>{e.preventDefault();soltar()});
b.addEventListener('mousedown',()=>pulsar(d));b.addEventListener('mouseup',soltar);b.addEventListener('mouseleave',()=>{if(dir===d)soltar()})}
document.getElementById('jugar').onclick=()=>fetch('/jugar');
setInterval(()=>fetch('/estado').then(r=>r.json()).then(s=>{
document.getElementById('info').textContent=s.modo=='jugando'?('Puntos: '+s.puntos+'  Vidas: '+s.vidas):(s.modo=='fin'?('Fin! Puntos: '+s.puntos+'  Record: '+s.record):('Record: '+s.record));
document.getElementById('jugar').style.visibility=s.modo=='jugando'?'hidden':'visible'}).catch(()=>{}),500);
</script></body></html>)HTML";

void configurarWeb() {
  WiFi.mode(WIFI_AP);
  WiFi.softAP(WIFI_NOMBRE, WIFI_CLAVE);
  dns.start(53, "*", WiFi.softAPIP());          // portal cautivo: la web se abre sola en el móvil

  servidor.on("/", []() {
    if (modo == FIN || modo == ESPERANDO) { modo = ESPERANDO; ultimaActividad = millis(); }
    servidor.send_P(200, "text/html", PAGINA);
  });
  servidor.on("/jugar", []() { empezarJuego(); servidor.send(200, "text/plain", "ok"); });
  servidor.on("/c", []() {
    direccion = constrain(servidor.arg("d").toInt(), -1, 1);
    ultimaOrden = ultimaActividad = millis();
    servidor.send(200, "text/plain", "ok");
  });
  servidor.on("/estado", []() {
    char json[96];
    const char *m = modo == JUGANDO ? "jugando" : (modo == FIN ? "fin" : "esperando");
    snprintf(json, sizeof(json), "{\"modo\":\"%s\",\"puntos\":%d,\"vidas\":%d,\"record\":%d}", m, puntos, vidas, record);
    servidor.send(200, "application/json", json);
  });
  servidor.onNotFound([]() {
    servidor.sendHeader("Location", "http://" + WiFi.softAPIP().toString() + "/");
    servidor.send(302, "text/plain", "");
  });
  servidor.begin();
}

// ¿Está el juego activo? (si nadie toca el móvil en 60 s, vuelven las escenas)
bool juegoActivo() {
  if (modo == JUGANDO) {
    if (millis() - ultimaActividad > 60000) { modo = ESPERANDO; return false; }
    return true;
  }
  if (modo == FIN) {
    if (millis() - finJuego > 12000) { modo = ESPERANDO; ultimaActividad = 0; return false; }
    return true;
  }
  return ultimaActividad != 0 && millis() - ultimaActividad < 30000;   // pantalla "pulsa jugar"
}

// ================== ESCENA 1: ÁRBOL ==================
void escenaArbol() {
  lienzo->fillScreen(0);
  dibujarTexto();
  lienzo->fillRect(0, 0, arbolAncho() + 16, H, 0);
  dibujarArbol();
  dibujarRegalos();
  scrollX--;
  int anchoTexto = strlen(MENSAJE) * 12;
  if (scrollX < -anchoTexto) scrollX = W;
}

// ================== GESTOR DE PASES ==================
const int NUM_ESCENAS = 5;
const uint32_t DURACION[NUM_ESCENAS] = { 20000, 14000, 15000, 16000, 18000 };   // ms de cada pase
int escena = 0;
uint32_t inicioEscena = 0;

void volcarAlPanel() {
  uint16_t *buf = lienzo->getBuffer();
  for (int y = 0; y < H; y++)
    for (int x = 0; x < W; x++)
      if (ROTAR_180) panel->drawPixel(W - 1 - x, H - 1 - y, buf[y * W + x]);
      else           panel->drawPixel(x, y, buf[y * W + x]);
}

void setup() {
  HUB75_I2S_CFG mxconfig(PANEL_RES_X, PANEL_RES_Y, PANEL_CHAIN);
  // Si tu cableado no usa los pines por defecto, ajústalos aquí:
  // mxconfig.gpio.r1 = 25; mxconfig.gpio.g1 = 26; mxconfig.gpio.b1 = 27;
  // mxconfig.gpio.r2 = 14; mxconfig.gpio.g2 = 12; mxconfig.gpio.b2 = 13;
  // mxconfig.gpio.a = 23; mxconfig.gpio.b = 19; mxconfig.gpio.c = 5; mxconfig.gpio.d = 17;
  // mxconfig.gpio.lat = 4; mxconfig.gpio.oe = 15; mxconfig.gpio.clk = 16;
  mxconfig.clkphase = false;        // si ves píxeles desplazados, prueba true

  dma_display = new MatrixPanel_I2S_DMA(mxconfig);
  dma_display->begin();
  dma_display->setBrightness8(BRILLO);
  dma_display->clearScreen();

  panel  = new VirtualMatrixPanel(*dma_display, NUM_ROWS, NUM_COLS,
                                  PANEL_RES_X, PANEL_RES_Y, CHAIN_TYPE);
  lienzo = new GFXcanvas16(W, H);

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
  REYES[0] = { rgb(200, 150, 0), rgb(255, 190, 150), rgb(240, 240, 240) };   // Melchor
  REYES[1] = { rgb(0, 140, 60),  rgb(240, 170, 120), rgb(120, 60, 20) };    // Gaspar
  REYES[2] = { rgb(120, 40, 170), rgb(110, 60, 30),  rgb(20, 20, 20) };     // Baltasar
  prefs.begin("panel", false);
  record = prefs.getInt("record", 0);
  configurarWeb();
  prepararBolas();
  scrollX = W;
  inicioEscena = millis();
}

void loop() {
  dns.processNextRequest();
  servidor.handleClient();

  if (juegoActivo()) {
    dma_display->setBrightness8(BRILLO);
    pantallaJuego();
    volcarAlPanel();
    frame++;
    delay(15);
    return;
  }

  uint32_t t = millis() - inicioEscena;
  if (t > DURACION[escena]) {
    escena = (escena + 1) % NUM_ESCENAS;
    inicioEscena = millis();
    t = 0;
    if (escena == 0) scrollX = W;
  }

  // Fundido suave entre pases
  uint32_t d = DURACION[escena];
  int b = BRILLO;
  if (t < 600)          b = BRILLO * t / 600;
  else if (t > d - 600) b = BRILLO * (d - t) / 600;
  dma_display->setBrightness8(max(1, b));

  switch (escena) {
    case 0: escenaArbol();      break;
    case 1: escenaPapaNoel(t);  break;
    case 2: escenaMunieco(t);   break;
    case 3: escenaChimenea(t);  break;
    case 4: escenaReyes(t);     break;
  }
  if (escena != 3 && escena != 4) moverNieve();   // ni en casa ni en el desierto nieva
  volcarAlPanel();

  frame++;
  delay(20);
}
