/*
  ASSISTENTE DE MESA - FASE 1: OUVIR E TRANSCREVER
  ESP32 + INMP441 (mic) + Display ST7735 (olhos) + WiFi + Groq (Whisper gratuito)

  O QUE ESSE CODIGO FAZ:
  1. Fica monitorando o volume do microfone (olhos em FELIZ/repouso)
  2. Quando detecta que voce comecou a falar, muda pra OUVINDO e grava
     uns segundos de audio
  3. Muda pra PENSANDO e manda o audio gravado pra API da Groq
     (Whisper, gratuito) transcrever
  4. Mostra o texto reconhecido no Serial Monitor
  5. Volta pro repouso (FELIZ)

  Esse e so o "ouvido" do assistente. No proximo passo vamos adicionar
  a resposta com IA e a voz de volta (Text-to-Speech).

  PREENCHA ANTES DE GRAVAR:
  - WIFI_SSID / WIFI_SENHA
  - GROQ_API_KEY (gratis em console.groq.com)

  Bibliotecas necessarias:
  - Adafruit ST7735 and ST7789 Library
  - Adafruit GFX Library
  - ArduinoJson (instalar pelo Gerenciador de Bibliotecas)
*/

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>
#include <driver/i2s.h>

// ------------- PREENCHA AQUI -------------
const char* WIFI_SSID  = "NOME_DA_SUA_REDE";
const char* WIFI_SENHA = "SENHA_DA_SUA_REDE";
const char* GROQ_API_KEY = "gsk_SUACHAVEAQUI";
// ------------------------------------------

// ---------------- DISPLAY ----------------
#define TFT_CS 5
#define TFT_RST 4
#define TFT_DC 2
Adafruit_ST7735 display = Adafruit_ST7735(TFT_CS, TFT_DC, TFT_RST);

#define COR_FUNDO ST7735_BLACK
#define COR_OLHO ST7735_CYAN

enum Estado { FELIZ, OUVINDO, PENSANDO, SURPRESO };
Estado estadoAtual = FELIZ;

int olhoLargura = 26, olhoAltura = 34;
int olhoEsqX = 40, olhoDirX = 104, olhoY = 60;

// ---------------- MICROFONE ----------------
#define MIC_WS   32
#define MIC_SCK  14
#define MIC_SD   33

#define SAMPLE_RATE      16000
#define BUFFER_SAMPLES   512
#define LIMIAR_VOLUME    5000     // acima disso, considera que comecou a falar
#define DURACAO_GRAVACAO_S 4      // segundos de gravacao apos detectar fala

int32_t bufferLeitura[BUFFER_SAMPLES];

// Buffer de gravacao: 4s a 16kHz, 16 bits = 128000 bytes (~125KB)
const int TOTAL_AMOSTRAS_GRAVACAO = SAMPLE_RATE * DURACAO_GRAVACAO_S;
int16_t* bufferGravacao;

void setup() {
  Serial.begin(115200);
  delay(300);

  display.initR(INITR_BLACKTAB);
  display.setRotation(1);
  desenharEstado(FELIZ);

  bufferGravacao = (int16_t*) malloc(TOTAL_AMOSTRAS_GRAVACAO * sizeof(int16_t));
  if (bufferGravacao == NULL) {
    Serial.println("ERRO: sem memoria suficiente pro buffer de gravacao!");
  }

  configurarMicrofone();
  conectarWiFi();

  Serial.println("Pronto! Pode falar.");
}

void loop() {
  int32_t volume = medirVolume();

  if (volume > LIMIAR_VOLUME) {
    Serial.println("Fala detectada! Gravando...");
    estadoAtual = OUVINDO;
    desenharEstado(OUVINDO);

    gravarAudio();

    estadoAtual = PENSANDO;
    desenharEstado(PENSANDO);
    Serial.println("Enviando para transcricao...");

    String textoReconhecido = transcreverAudio();

    Serial.print("Voce disse: ");
    Serial.println(textoReconhecido);

    estadoAtual = SURPRESO;
    desenharEstado(SURPRESO);
    delay(600);

    estadoAtual = FELIZ;
    desenharEstado(FELIZ);
  }

  delay(50);
}

// ---------------------------------------------------------------
// AUDIO
// ---------------------------------------------------------------
int32_t medirVolume() {
  size_t bytesLidos = 0;
  i2s_read(I2S_NUM_0, bufferLeitura, sizeof(bufferLeitura), &bytesLidos, portMAX_DELAY);
  int amostras = bytesLidos / sizeof(int32_t);

  int32_t maximo = 0;
  for (int i = 0; i < amostras; i++) {
    int32_t valor = abs(bufferLeitura[i] >> 14);
    if (valor > maximo) maximo = valor;
  }
  return maximo;
}

void gravarAudio() {
  int amostrasGravadas = 0;

  while (amostrasGravadas < TOTAL_AMOSTRAS_GRAVACAO) {
    size_t bytesLidos = 0;
    i2s_read(I2S_NUM_0, bufferLeitura, sizeof(bufferLeitura), &bytesLidos, portMAX_DELAY);
    int amostras = bytesLidos / sizeof(int32_t);

    for (int i = 0; i < amostras && amostrasGravadas < TOTAL_AMOSTRAS_GRAVACAO; i++) {
      int32_t valor = bufferLeitura[i] >> 14;
      if (valor > 32767) valor = 32767;
      if (valor < -32768) valor = -32768;
      bufferGravacao[amostrasGravadas++] = (int16_t)valor;
    }
  }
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

// ---------------------------------------------------------------
// WIFI
// ---------------------------------------------------------------
void conectarWiFi() {
  WiFi.begin(WIFI_SSID, WIFI_SENHA);
  Serial.print("Conectando ao WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(400);
    Serial.print(".");
  }
  Serial.println();
  Serial.print("Conectado! IP: ");
  Serial.println(WiFi.localIP());
}

// ---------------------------------------------------------------
// WHISPER API (transcricao)
// ---------------------------------------------------------------
String transcreverAudio() {
  WiFiClientSecure client;
  client.setInsecure(); // simplificacao p/ prototipo - pula validacao de certificado

  if (!client.connect("api.groq.com", 443)) {
    Serial.println("Falha ao conectar na API da Groq");
    return "";
  }

  String boundary = "----ESP32Boundary7MA4YWxkTrZu0gW";
  int totalAmostras = TOTAL_AMOSTRAS_GRAVACAO;
  int tamanhoWav = 44 + totalAmostras * sizeof(int16_t);

  String parteModelo =
    "--" + boundary + "\r\n"
    "Content-Disposition: form-data; name=\"model\"\r\n\r\n"
    "whisper-large-v3\r\n";

  String parteArquivoInicio =
    "--" + boundary + "\r\n"
    "Content-Disposition: form-data; name=\"file\"; filename=\"audio.wav\"\r\n"
    "Content-Type: audio/wav\r\n\r\n";

  String parteFinal = "\r\n--" + boundary + "--\r\n";

  int tamanhoTotal = parteModelo.length() + parteArquivoInicio.length()
                      + tamanhoWav + parteFinal.length();

  client.println("POST /openai/v1/audio/transcriptions HTTP/1.1");
  client.println("Host: api.groq.com");
  client.println("Authorization: Bearer " + String(GROQ_API_KEY));
  client.println("Content-Type: multipart/form-data; boundary=" + boundary);
  client.println("Content-Length: " + String(tamanhoTotal));
  client.println("Connection: close");
  client.println();

  client.print(parteModelo);
  client.print(parteArquivoInicio);

  // Cabecalho WAV (44 bytes) + amostras de audio
  escreverCabecalhoWav(client, totalAmostras);
  client.write((uint8_t*)bufferGravacao, totalAmostras * sizeof(int16_t));

  client.print(parteFinal);

  // Espera a resposta
  unsigned long inicio = millis();
  while (client.connected() && !client.available()) {
    if (millis() - inicio > 15000) {
      Serial.println("Timeout esperando resposta");
      return "";
    }
    delay(50);
  }

  // Pula os cabecalhos HTTP
  while (client.connected()) {
    String linha = client.readStringUntil('\n');
    if (linha == "\r") break;
  }

  String corpo = client.readString();
  client.stop();

  // Extrai o texto do JSON de resposta
  DynamicJsonDocument doc(4096);
  DeserializationError erro = deserializeJson(doc, corpo);
  if (erro) {
    Serial.print("Erro ao interpretar resposta: ");
    Serial.println(corpo);
    return "";
  }

  const char* texto = doc["text"];
  return texto ? String(texto) : "";
}

void escreverCabecalhoWav(WiFiClientSecure &client, int totalAmostras) {
  int tamanhoDados = totalAmostras * sizeof(int16_t);
  int tamanhoArquivo = 36 + tamanhoDados;

  uint8_t cabecalho[44];
  memcpy(cabecalho, "RIFF", 4);
  cabecalho[4] = tamanhoArquivo & 0xFF;
  cabecalho[5] = (tamanhoArquivo >> 8) & 0xFF;
  cabecalho[6] = (tamanhoArquivo >> 16) & 0xFF;
  cabecalho[7] = (tamanhoArquivo >> 24) & 0xFF;
  memcpy(cabecalho + 8, "WAVE", 4);
  memcpy(cabecalho + 12, "fmt ", 4);
  cabecalho[16] = 16; cabecalho[17] = 0; cabecalho[18] = 0; cabecalho[19] = 0;
  cabecalho[20] = 1; cabecalho[21] = 0;  // PCM
  cabecalho[22] = 1; cabecalho[23] = 0;  // mono
  uint32_t taxa = SAMPLE_RATE;
  cabecalho[24] = taxa & 0xFF;
  cabecalho[25] = (taxa >> 8) & 0xFF;
  cabecalho[26] = (taxa >> 16) & 0xFF;
  cabecalho[27] = (taxa >> 24) & 0xFF;
  uint32_t byteRate = SAMPLE_RATE * 2;
  cabecalho[28] = byteRate & 0xFF;
  cabecalho[29] = (byteRate >> 8) & 0xFF;
  cabecalho[30] = (byteRate >> 16) & 0xFF;
  cabecalho[31] = (byteRate >> 24) & 0xFF;
  cabecalho[32] = 2; cabecalho[33] = 0;   // block align
  cabecalho[34] = 16; cabecalho[35] = 0;  // bits por amostra
  memcpy(cabecalho + 36, "data", 4);
  cabecalho[40] = tamanhoDados & 0xFF;
  cabecalho[41] = (tamanhoDados >> 8) & 0xFF;
  cabecalho[42] = (tamanhoDados >> 16) & 0xFF;
  cabecalho[43] = (tamanhoDados >> 24) & 0xFF;

  client.write(cabecalho, 44);
}

// ---------------------------------------------------------------
// DESENHO SIMPLES DOS OLHOS (versao reduzida so p/ este teste)
// ---------------------------------------------------------------
void desenharEstado(Estado e) {
  display.fillScreen(COR_FUNDO);
  switch (e) {
    case FELIZ:
      display.fillRoundRect(olhoEsqX - olhoLargura/2, olhoY - olhoAltura/2, olhoLargura, olhoAltura, 10, COR_OLHO);
      display.fillRoundRect(olhoDirX - olhoLargura/2, olhoY - olhoAltura/2, olhoLargura, olhoAltura, 10, COR_OLHO);
      break;
    case OUVINDO:
      display.fillRoundRect(olhoEsqX - olhoLargura/2, olhoY - olhoAltura/2 - 4, olhoLargura, olhoAltura + 8, 10, COR_OLHO);
      display.fillRoundRect(olhoDirX - olhoLargura/2, olhoY - olhoAltura/2 - 4, olhoLargura, olhoAltura + 8, 10, COR_OLHO);
      break;
    case PENSANDO:
      display.fillRoundRect(olhoEsqX - olhoLargura/2, olhoY - 6, olhoLargura, 12, 6, COR_OLHO);
      display.fillRoundRect(olhoDirX - olhoLargura/2, olhoY - 6, olhoLargura, 12, 6, COR_OLHO);
      break;
    case SURPRESO:
      display.fillCircle(olhoEsqX, olhoY, olhoLargura/2 + 4, COR_OLHO);
      display.fillCircle(olhoDirX, olhoY, olhoLargura/2 + 4, COR_OLHO);
      break;
  }
}