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
  prepararBolas();
  scrollX = W;
}

void loop() {
  lienzo->fillScreen(0);

  dibujarTexto();
  lienzo->fillRect(0, 0, arbolAncho() + 16, H, 0);   // el texto pasa "por detrás" del árbol
  dibujarArbol();
  dibujarRegalos();
  moverNieve();

  volcarAlPanel();

  scrollX--;
  int anchoTexto = strlen(MENSAJE) * 12;
  if (scrollX < -anchoTexto) scrollX = W;

  frame++;
  delay(25);
}
