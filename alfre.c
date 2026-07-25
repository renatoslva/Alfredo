/*
  ASSISTENTE DE MESA - OLHOS ANIMADOS + AUDIO
  ESP32 + Display TFT SPI 1.8" (ST7735, 128x160)
          + INMP441 (microfone I2S) + MAX98357A (amplificador I2S)

  Bibliotecas necessárias (Gerenciador de Bibliotecas da Arduino IDE):
  - Adafruit ST7735 and ST7789 Library
  - Adafruit GFX Library
  (driver I2S já vem junto do core do ESP32)

  Ligação DISPLAY (SPI de hardware - VSPI):
  VCC -> 3V3 | GND -> GND | CS -> D5 | RESET -> D4
  A0/DC -> D2 | SDA -> D23 | SCK -> D18 | LED -> 3V3

  Ligação MAX98357A (alto-falante):
  VIN -> 3V3 | GND -> GND | LRC -> D25 | BCLK -> D26 | DIN -> D27

  Ligação INMP441 (microfone):
  VDD -> 3V3 | GND -> GND | SD -> D33 | SCK -> D14 | WS -> D32 | L/R -> GND

  IMPORTANTE: o loopback de áudio (ler o mic e tocar no alto-falante)
  roda a cada volta do loop() junto com a animação. Isso é só um teste
  de hardware - quando integrarmos a API de voz, essa parte vai ser
  substituída por gravação sob comando + envio pra nuvem.
*/

#include <Wire.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>
#include <driver/i2s.h>

// ---------------- DISPLAY ----------------
#define TFT_CS 5
#define TFT_RST 4
#define TFT_DC 2
Adafruit_ST7735 display = Adafruit_ST7735(TFT_CS, TFT_DC, TFT_RST);

#define COR_FUNDO ST7735_BLACK
#define COR_OLHO ST7735_CYAN
#define COR_GATINHO ST7735_WHITE

enum Estado { IDLE, FELIZ, OUVINDO, PENSANDO, PISCANDO, TRISTE, SURPRESO };
Estado estadoAtual = FELIZ;

int olhoEsqLargura = 22, olhoEsqAltura = 30;
int olhoDirLargura = 30, olhoDirAltura = 40;
int olhoEsqX = 40;
int olhoDirX = 104;
int olhoY = 60;

unsigned long ultimoPiscar = 0;
unsigned long intervaloPiscar = 4000;

unsigned long ultimoTour = 0;
const unsigned long intervaloTour = 180000UL; // 3 minutos (em ms)

int offsetX = 0;
int offsetY = 0;

struct Ponto { int dx; int dy; };
Ponto cantosTour[] = {
  { -24, -24 }, { 24, -24 }, { -24, 24 }, { 24, 24 },
};
const int NUM_CANTOS = 4;

// ---------------- AUDIO ----------------
#define MIC_WS   32
#define MIC_SCK  14
#define MIC_SD   33
#define SPK_LRC  25
#define SPK_BCLK 26
#define SPK_DIN  27

#define SAMPLE_RATE     16000
#define BUFFER_SAMPLES  512

int32_t bufferLeitura[BUFFER_SAMPLES];
int16_t bufferEscrita[BUFFER_SAMPLES];

void configurarMicrofone();
void configurarAltoFalante();
void processarAudio();

// ---------------- SETUP / LOOP ----------------
void setup() {
  Serial.begin(115200);
  delay(300);

  display.initR(INITR_BLACKTAB);
  display.setRotation(1);
  display.fillScreen(COR_FUNDO);

  configurarMicrofone();
  configurarAltoFalante();
  Serial.println("Audio pronto. Olhos prontos.");

  tourCuriosidade();
  ultimoTour = millis();
}

void loop() {
  if ((estadoAtual == IDLE || estadoAtual == FELIZ || estadoAtual == SURPRESO) &&
      millis() - ultimoPiscar > intervaloPiscar) {
    piscar();
    ultimoPiscar = millis();
  }

  if (millis() - ultimoTour > intervaloTour) {
    tourCuriosidade();
    ultimoTour = millis();
  }

  desenharEstado(estadoAtual);

  processarAudio(); // loopback: capta o mic e toca no alto-falante
}

// ---------------------------------------------------------------
// AUDIO
// ---------------------------------------------------------------
void processarAudio() {
  size_t bytesLidos = 0;
  i2s_read(I2S_NUM_0, bufferLeitura, sizeof(bufferLeitura), &bytesLidos, portMAX_DELAY);

  int amostrasLidas = bytesLidos / sizeof(int32_t);
  if (amostrasLidas == 0) return;

  for (int i = 0; i < amostrasLidas; i++) {
    int32_t amostra = bufferLeitura[i] >> 14;
    if (amostra > 32767) amostra = 32767;
    if (amostra < -32768) amostra = -32768;
    bufferEscrita[i] = (int16_t)amostra;
  }

  size_t bytesEscritos = 0;
  i2s_write(I2S_NUM_1, bufferEscrita, amostrasLidas * sizeof(int16_t), &bytesEscritos, portMAX_DELAY);
}

void configurarMicrofone() {
  i2s_config_t config = {
    .mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX),
    .sample_rate = SAMPLE_RATE,
    .bits_per_sample = I2S_BITS_PER_SAMPLE_32BIT,
    .channel_format = I2S_CHANNEL_FMT_ONLY_LEFT,
    .communication_format = I2S_COMM_FORMAT_STAND_I2S,
    .intr_alloc_flags = ESP_INTR_FLAG_LEVEL1,
    .dma_buf_count = 4,
    .dma_buf_len = BUFFER_SAMPLES,
    .use_apll = false
  };
  i2s_pin_config_t pins = {
    .mck_io_num = I2S_PIN_NO_CHANGE,
    .bck_io_num = MIC_SCK,
    .ws_io_num = MIC_WS,
    .data_out_num = I2S_PIN_NO_CHANGE,
    .data_in_num = MIC_SD
  };
  i2s_driver_install(I2S_NUM_0, &config, 0, NULL);
  i2s_set_pin(I2S_NUM_0, &pins);
}

void configurarAltoFalante() {
  i2s_config_t config = {
    .mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX),
    .sample_rate = SAMPLE_RATE,
    .bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT,
    .channel_format = I2S_CHANNEL_FMT_ONLY_LEFT,
    .communication_format = I2S_COMM_FORMAT_STAND_I2S,
    .intr_alloc_flags = ESP_INTR_FLAG_LEVEL1,
    .dma_buf_count = 4,
    .dma_buf_len = BUFFER_SAMPLES,
    .use_apll = false
  };
  i2s_pin_config_t pins = {
    .mck_io_num = I2S_PIN_NO_CHANGE,
    .bck_io_num = SPK_BCLK,
    .ws_io_num = SPK_LRC,
    .data_out_num = SPK_DIN,
    .data_in_num = I2S_PIN_NO_CHANGE
  };
  i2s_driver_install(I2S_NUM_1, &config, 0, NULL);
  i2s_set_pin(I2S_NUM_1, &pins);
}

// ---------------------------------------------------------------
// TOUR DE CURIOSIDADE
// ---------------------------------------------------------------
void tourCuriosidade() {
  for (int i = 0; i < NUM_CANTOS; i++) {
    moverOlhosPara(cantosTour[i].dx, cantosTour[i].dy, 18, 15);
    desenharCenaProcurando(i);
    delay(800);
  }

  moverOlhosPara(0, 0, 18, 15);

  estadoAtual = SURPRESO;
  desenharEstado(SURPRESO);
  delay(700);

  estadoAtual = FELIZ;
}

void moverOlhosPara(int destX, int destY, int passos, int atrasoMs) {
  int origX = offsetX;
  int origY = offsetY;

  for (int p = 1; p <= passos; p++) {
    offsetX = origX + (destX - origX) * p / passos;
    offsetY = origY + (destY - origY) * p / passos;
    desenharOlhosCuriosos(offsetX, offsetY);
    delay(atrasoMs);
  }

  offsetX = destX;
  offsetY = destY;
}

// ---------------------------------------------------------------
// DESENHO DOS ESTADOS
// ---------------------------------------------------------------
void desenharEstado(Estado e) {
  display.fillScreen(COR_FUNDO);

  int topoEsq = olhoY - olhoEsqAltura / 2 - 6;
  int topoDir = olhoY - olhoDirAltura / 2 - 6;
  int bocaY = olhoY + olhoDirAltura / 2 + 18;

  switch (e) {
    case IDLE:
      desenharOlhoOval(olhoEsqX, olhoY, olhoEsqLargura, olhoEsqAltura);
      desenharOlhoOval(olhoDirX, olhoY, olhoDirLargura, olhoDirAltura);
      desenharSobrancelha(olhoEsqX, topoEsq, olhoEsqLargura, 1);
      desenharSobrancelha(olhoDirX, topoDir, olhoDirLargura, 1);
      desenharBocaReta(80, bocaY, 20);
      break;

    case FELIZ:
      desenharOlhoOval(olhoEsqX, olhoY, olhoEsqLargura, olhoEsqAltura);
      desenharOlhoOval(olhoDirX, olhoY, olhoDirLargura, olhoDirAltura);
      desenharSobrancelha(olhoEsqX, topoEsq, olhoEsqLargura, 5);
      desenharSobrancelha(olhoDirX, topoDir, olhoDirLargura, 5);
      desenharBocaSorriso(80, bocaY, 26);
      break;

    case OUVINDO:
      desenharOlhoOval(olhoEsqX, olhoY, olhoEsqLargura, olhoEsqAltura + 8);
      desenharOlhoOval(olhoDirX, olhoY, olhoDirLargura, olhoDirAltura + 8);
      desenharSobrancelha(olhoEsqX, topoEsq - 4, olhoEsqLargura, 3);
      desenharSobrancelha(olhoDirX, topoDir - 4, olhoDirLargura, 3);
      desenharBocaO(80, bocaY, 4);
      break;

    case PENSANDO:
      desenharOlhoPensando(olhoEsqX, olhoY, olhoEsqLargura);
      desenharOlhoPensando(olhoDirX, olhoY, olhoDirLargura);
      desenharSobrancelha(olhoEsqX, topoEsq, olhoEsqLargura, 2);
      desenharSobrancelha(olhoDirX, topoDir, olhoDirLargura, 7);
      desenharBocaPensativa(80, bocaY, 22);
      break;

    case PISCANDO:
      desenharOlhoPiscando(olhoEsqX, olhoY, olhoEsqLargura);
      desenharOlhoPiscando(olhoDirX, olhoY, olhoDirLargura);
      desenharSobrancelha(olhoEsqX, topoEsq, olhoEsqLargura, 3);
      desenharSobrancelha(olhoDirX, topoDir, olhoDirLargura, 3);
      desenharBocaSorriso(80, bocaY, 26);
      break;

    case TRISTE:
      desenharOlhoTriste(olhoEsqX, olhoY, olhoEsqLargura, olhoEsqAltura, -1);
      desenharOlhoTriste(olhoDirX, olhoY, olhoDirLargura, olhoDirAltura, 1);
      desenharSobrancelha(olhoEsqX, topoEsq, olhoEsqLargura, -5);
      desenharSobrancelha(olhoDirX, topoDir, olhoDirLargura, -5);
      desenharBocaTriste(80, bocaY, 22);
      break;

    case SURPRESO:
      desenharOlhoSurpreso(olhoEsqX, olhoY, olhoEsqLargura, olhoEsqAltura);
      desenharOlhoSurpreso(olhoDirX, olhoY, olhoDirLargura, olhoDirAltura);
      desenharSobrancelha(olhoEsqX, topoEsq - 6, olhoEsqLargura, 7);
      desenharSobrancelha(olhoDirX, topoDir - 6, olhoDirLargura, 7);
      desenharBocaO(80, bocaY, 6);
      break;
  }
}

void desenharOlhoOval(int cx, int cy, int largura, int altura) {
  display.fillRoundRect(cx - largura / 2, cy - altura / 2, largura, altura, largura / 2, COR_OLHO);
}

void desenharSobrancelha(int cx, int topoY, int largura, int curvatura) {
  int meio = largura / 2;
  display.drawLine(cx - meio, topoY, cx, topoY - curvatura, COR_OLHO);
  display.drawLine(cx, topoY - curvatura, cx + meio, topoY, COR_OLHO);
}

void desenharBocaSorriso(int cx, int cy, int largura) {
  int meio = largura / 2;
  display.drawLine(cx - meio, cy, cx, cy + 8, COR_OLHO);
  display.drawLine(cx, cy + 8, cx + meio, cy, COR_OLHO);
}

void desenharBocaTriste(int cx, int cy, int largura) {
  int meio = largura / 2;
  display.drawLine(cx - meio, cy, cx, cy - 8, COR_OLHO);
  display.drawLine(cx, cy - 8, cx + meio, cy, COR_OLHO);
}

void desenharBocaReta(int cx, int cy, int largura) {
  display.drawFastHLine(cx - largura / 2, cy, largura, COR_OLHO);
}

void desenharBocaO(int cx, int cy, int raio) {
  display.fillCircle(cx, cy, raio, COR_OLHO);
}

void desenharBocaPensativa(int cx, int cy, int largura) {
  display.drawFastHLine(cx - largura / 2 + 4, cy, largura - 10, COR_OLHO);
  display.drawLine(cx + largura / 2 - 6, cy, cx + largura / 2 - 6, cy - 4, COR_OLHO);
}

void desenharOlhoTriste(int cx, int cy, int largura, int altura, int direcao) {
  desenharOlhoOval(cx, cy, largura, altura);
  display.fillTriangle(
    cx - largura / 2, cy - altura / 2,
    cx + (largura / 2) * direcao, cy - altura / 2 - 8,
    cx + largura / 2, cy - altura / 2,
    COR_FUNDO);
}

void desenharOlhoPensando(int cx, int cy, int largura) {
  display.fillRoundRect(cx - largura / 2, cy - 6, largura, 12, 6, COR_OLHO);
}

void desenharOlhoPiscando(int cx, int cy, int largura) {
  display.fillRoundRect(cx - largura / 2, cy - 3, largura, 6, 3, COR_OLHO);
}

void desenharOlhoSurpreso(int cx, int cy, int largura, int altura) {
  int l = largura + 6;
  int a = altura + 6;
  display.fillRoundRect(cx - l / 2, cy - a / 2, l, a, l / 2, COR_OLHO);
  display.fillCircle(cx, cy, 4, COR_FUNDO);
}

void desenharOlhoComPupila(int cx, int cy, int largura, int altura, int px, int py) {
  desenharOlhoOval(cx, cy, largura, altura);
  display.fillCircle(cx + px, cy + py, 4, COR_FUNDO);
}

void desenharOlhosCuriosos(int ox, int oy) {
  display.fillScreen(COR_FUNDO);
  int px = constrain(ox / 4, -5, 5);
  int py = constrain(oy / 4, -5, 5);
  desenharOlhoComPupila(olhoEsqX + ox, olhoY + oy, olhoEsqLargura, olhoEsqAltura, px, py);
  desenharOlhoComPupila(olhoDirX + ox, olhoY + oy, olhoDirLargura, olhoDirAltura, px, py);
}

void desenharOlhoProcurando(int cx, int cy, int largura, int dx, int dy) {
  int altura = 10;
  display.fillRoundRect(cx - largura / 2, cy - altura / 2, largura, altura, altura / 2, COR_OLHO);

  int px = constrain(dx / 5, -5, 5);
  int py = constrain(dy / 5, -5, 5);
  display.fillCircle(cx + px, cy + py, 3, COR_FUNDO);

  int inclinacao = (dx >= 0) ? 3 : -3;
  display.drawLine(cx - largura / 2 - 2, cy - altura / 2 - 4, cx + largura / 2 + 2, cy - altura / 2 - 4 - inclinacao, COR_OLHO);
}

void desenharCenaProcurando(int canto) {
  display.fillScreen(COR_FUNDO);
  int dx = cantosTour[canto].dx;
  int dy = cantosTour[canto].dy;
  desenharOlhoProcurando(olhoEsqX + offsetX, olhoY + offsetY, olhoEsqLargura, dx, dy);
  desenharOlhoProcurando(olhoDirX + offsetX, olhoY + offsetY, olhoDirLargura, dx, dy);
  desenharGatinho(canto);
}

void desenharGatinho(int canto) {
  int ax, ay, sx, sy;
  switch (canto) {
    case 0: ax = 0; ay = 0; sx = 1; sy = 1; break;
    case 1: ax = 159; ay = 0; sx = -1; sy = 1; break;
    case 2: ax = 0; ay = 127; sx = 1; sy = -1; break;
    default: ax = 159; ay = 127; sx = -1; sy = -1; break;
  }

  display.fillCircle(ax, ay, 11, COR_GATINHO);
  display.fillTriangle(
    ax + sx * 2, ay + sy * 9,
    ax + sx * 9, ay + sy * 2,
    ax + sx * 12, ay + sy * 11,
    COR_GATINHO);
  display.fillCircle(ax + sx * 6, ay + sy * 5, 2, COR_FUNDO);
  display.fillCircle(ax + sx * 11, ay + sy * 3, 2, COR_FUNDO);
}

void piscar() {
  Estado guardado = estadoAtual;
  desenharEstado(PISCANDO);
  delay(150);
  estadoAtual = guardado;
}