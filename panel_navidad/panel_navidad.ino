// Escena navideña para panel HUB75 (módulos P5 64x32) con ESP32
// Librerías (Arduino IDE > Gestor de librerías):
//   - "ESP32 HUB75 LED MATRIX PANEL DMA Display" (mrcodetastic), versión 3.0.11
//   - "Adafruit GFX Library"
// Pines: los de por defecto de la librería (R1=25 G1=26 B1=27 R2=14 G2=12 B2=13
//        A=23 B=19 C=5 D=17 LAT=4 OE=15 CLK=16), que coinciden con tu cableado.

#include <ESP32-HUB75-MatrixPanel-I2S-DMA.h>
#include <ESP32-VirtualMatrixPanel-I2S-DMA.h>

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
// ---------------------------------------

#define PANEL_CHAIN (NUM_ROWS * NUM_COLS)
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
const int NUM_ESCENAS = 3;
const uint32_t DURACION[NUM_ESCENAS] = { 20000, 14000, 15000 };   // ms de cada pase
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
  prepararBolas();
  scrollX = W;
  inicioEscena = millis();
}

void loop() {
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
  }
  moverNieve();
  volcarAlPanel();

  frame++;
  delay(20);
}
