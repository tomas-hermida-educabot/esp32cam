// === ESP32-CAM: I2C esclavo + AP con SSID dinámica + Servidor HTTP con streaming ===
// - AP: SSID "EBCAMxxxxxx" (xxxxxx = últimos 6 hex de la MAC STA), PASS real fija.
// - I2C (esclavo @0x08):
//      'W' -> "WS<ssid>WSWP<pass>WP"
//      'I' -> "WI<ip>WI"
// - HTTP (sobre el AP):
//      GET /         -> página simple con <img src="/stream">
//      GET /stream   -> MJPEG (multipart/x-mixed-replace)
//      GET /capture  -> foto JPG única
//
// Conectate al WiFi de la cámara y abrí: http://192.168.4.1/
//
// NOTA: No toques tu UNO; esto es 100% del lado de la ESP32-CAM.

#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <WebServer.h>
#include <esp_wifi.h>

#include "esp_camera.h"

// ---------------- PINES de cámara (AI Thinker) ----------------
#define PWDN_GPIO_NUM     32
#define RESET_GPIO_NUM    -1
#define XCLK_GPIO_NUM      0
#define SIOD_GPIO_NUM     26
#define SIOC_GPIO_NUM     27
#define Y9_GPIO_NUM       35
#define Y8_GPIO_NUM       34
#define Y7_GPIO_NUM       39
#define Y6_GPIO_NUM       36
#define Y5_GPIO_NUM       21
#define Y4_GPIO_NUM       19
#define Y3_GPIO_NUM       18
#define Y2_GPIO_NUM        5
#define VSYNC_GPIO_NUM    25
#define HREF_GPIO_NUM     23
#define PCLK_GPIO_NUM     22
// -------------------------------------------------------------

// ---------------- I2C ----------------
#define I2C_SLAVE_ADDR 0x08
#define I2C_SDA 14
#define I2C_SCL 15

// ---------------- AP (WiFi) ----------------
// SSID base: los últimos 6 chars se reemplazan con MAC (ej. EBCAMD14078)
static char        INNER_SSID[32] = "EBCAM000000";
static const char  INNER_PASS[]   = "nd6OJtRn1EB";   // WPA2 válida (>=8)

// ---------------- Buffers I2C ----------------
static char OUT_W[80];    // "WS<ssid>WSWP<pass>WP" + '\0'
static char OUT_I[24];    // "WI<ip>WI" + '\0'
static char IP_STR[16] = "0.0.0.0";

volatile uint8_t lastRequest = 0;

// ---------------- HTTP ----------------
WebServer server(80);

// ===== Utilidades AP/I2C ======================================================
static void makeDynamicSsidFromMac() {
  uint8_t mac[6] = {0};
  WiFi.mode(WIFI_AP_STA);                 // inicializa stack
  esp_wifi_get_mac(WIFI_IF_STA, mac);     // MAC de STA (única por chip)

  Serial.printf("[DBG] MAC STA: %02X:%02X:%02X:%02X:%02X:%02X\n",
                mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);

  char suffix[7];
  snprintf(suffix, sizeof(suffix), "%02X%02X%02X", mac[3], mac[4], mac[5]); // últimos 3 bytes

  size_t len = strlen(INNER_SSID);
  if (len >= 6) {
    memcpy(&INNER_SSID[len - 6], suffix, 6);
  } else {
    strncpy(INNER_SSID, suffix, sizeof(INNER_SSID) - 1);
    INNER_SSID[sizeof(INNER_SSID) - 1] = '\0';
  }
}

static void refreshApIp() {
  IPAddress ip = WiFi.softAPIP();
  snprintf(IP_STR, sizeof(IP_STR), "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
}

static void buildPayloads() {
  snprintf(OUT_W, sizeof(OUT_W), "WS%sWSWP%sWP", INNER_SSID, INNER_PASS);
  snprintf(OUT_I, sizeof(OUT_I), "WI%sWI", IP_STR);
}

// ===== Callbacks I2C ===========================================================
void onReceiveEvent(int len) {
  while (len-- > 0) lastRequest = (uint8_t)Wire.read(); // 'W' o 'I'
}

void onRequestEvent() {
  const char* resp = "ERR";
  if (lastRequest == 'W')      resp = OUT_W;
  else if (lastRequest == 'I') resp = OUT_I;
  Wire.write((const uint8_t*)resp, strlen(resp) + 1); // C-string con '\0'
}

// ===== Inicialización Cámara ===================================================
bool initCamera() {
  camera_config_t config;
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer   = LEDC_TIMER_0;
  config.pin_d0       = Y2_GPIO_NUM;
  config.pin_d1       = Y3_GPIO_NUM;
  config.pin_d2       = Y4_GPIO_NUM;
  config.pin_d3       = Y5_GPIO_NUM;
  config.pin_d4       = Y6_GPIO_NUM;
  config.pin_d5       = Y7_GPIO_NUM;
  config.pin_d6       = Y8_GPIO_NUM;
  config.pin_d7       = Y9_GPIO_NUM;
  config.pin_xclk     = XCLK_GPIO_NUM;
  config.pin_pclk     = PCLK_GPIO_NUM;
  config.pin_vsync    = VSYNC_GPIO_NUM;
  config.pin_href     = HREF_GPIO_NUM;
  config.pin_sscb_sda = SIOD_GPIO_NUM;
  config.pin_sscb_scl = SIOC_GPIO_NUM;
  config.pin_pwdn     = PWDN_GPIO_NUM;
  config.pin_reset    = RESET_GPIO_NUM;
  config.xclk_freq_hz = 20000000;                 // 20 MHz típico
  config.pixel_format = PIXFORMAT_JPEG;           // stream JPG

  // Si hay PSRAM, usar resolución alta; si no, bajar
  if (psramFound()) {
    config.frame_size   = FRAMESIZE_VGA;          // 640x480 (podés subir a SVGA/XGA)
    config.jpeg_quality = 10;                     // 0 (mejor) .. 63 (peor)
    config.fb_count     = 2;                      // 2 frames
  } else {
    config.frame_size   = FRAMESIZE_QVGA;         // 320x240 sin PSRAM
    config.jpeg_quality = 12;
    config.fb_count     = 1;
  }

  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) {
    Serial.printf("[CAM] Error init 0x%x\n", err);
    return false;
  }
  sensor_t* s = esp_camera_sensor_get();
  // Pequeños ajustes opcionales (rotación, brillo, etc.)
  // s->set_vflip(s, 1); // ejemplo
  Serial.println("[CAM] Inicializada OK");
  return true;
}

// ===== Servidor HTTP ===========================================================
// Página simple que embebe el stream
const char INDEX_HTML[] PROGMEM = R"HTML(
<!DOCTYPE html>
<html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<style>
  html,body{height:100%;margin:0;background:#000;}
  img{display:block;width:100vw;height:100vh;object-fit:contain;background:#000;}
</style>
</head>
<body>
  <img src="/stream" alt="">
</body></html>
)HTML";

// /stream → MJPEG
void handleStream() {
  WiFiClient client = server.client();
  if (!client) return;

  const char* BOUNDARY = "frame";
  String hdr = 
    "HTTP/1.1 200 OK\r\n"
    "Content-Type: multipart/x-mixed-replace; boundary=" + String(BOUNDARY) + "\r\n"
    "Cache-Control: no-cache\r\n"
    "Pragma: no-cache\r\n"
    "Connection: close\r\n\r\n";
  client.print(hdr);

  while (client.connected()) {
    camera_fb_t *fb = esp_camera_fb_get();
    if (!fb) break;

    client.printf("--%s\r\n", BOUNDARY);
    client.print("Content-Type: image/jpeg\r\n");
    client.printf("Content-Length: %u\r\n\r\n", fb->len);
    client.write(fb->buf, fb->len);
    client.print("\r\n");

    esp_camera_fb_return(fb);

    // pequeño pacing para no saturar
    delay(50);
  }
}

// /capture → una foto JPG
void handleCapture() {
  camera_fb_t *fb = esp_camera_fb_get();
  if (!fb) { server.send(503, "text/plain", "Camera Busy"); return; }

  server.sendHeader("Content-Type", "image/jpeg");
  server.sendHeader("Content-Disposition", "inline; filename=capture.jpg");
  server.send_P(200, "image/jpeg", (const char*)fb->buf, fb->len);
  esp_camera_fb_return(fb);
}

// /meta → JSON simple con SSID/IP (útil para la portada)
void handleMeta() {
  char json[128];
  snprintf(json, sizeof(json), "{\"ssid\":\"%s\",\"ip\":\"%s\"}", INNER_SSID, IP_STR);
  server.send(200, "application/json", json);
}

void setup() {
  Serial.begin(115200);
  Serial.println("ESP32-CAM: I2C esclavo + AP + Streaming");

  // 1) SSID dinámica por MAC (antes de subir el AP)
  makeDynamicSsidFromMac();
  Serial.printf("[DBG] SSID final: %s\n", INNER_SSID);

  // 2) I2C esclavo
  Wire.begin((uint8_t)I2C_SLAVE_ADDR, I2C_SDA, I2C_SCL, 100000);
  Wire.onReceive(onReceiveEvent);
  Wire.onRequest(onRequestEvent);

  // 3) Levantar AP (solo AP)
  WiFi.mode(WIFI_AP);
  bool ap_ok = WiFi.softAP(INNER_SSID, INNER_PASS);
  delay(200);
  refreshApIp();
  buildPayloads();

  Serial.printf("[WiFi] AP %s | SSID:%s | PASS:%s | IP:%s\n",
                ap_ok ? "OK" : "FALLO", INNER_SSID, INNER_PASS, IP_STR);

  // 4) Inicializar cámara
  if (!initCamera()) {
    Serial.println("[CAM] Falló init cámara (revisar alimentación/pines).");
  }

  // 5) Servidor HTTP
  server.on("/",       HTTP_GET, [](){ server.send_P(200, "text/html", INDEX_HTML); });
  server.on("/stream", HTTP_GET, handleStream);
  server.on("/capture",HTTP_GET, handleCapture);
  server.on("/meta",   HTTP_GET, handleMeta);
  server.begin();
  Serial.println("[HTTP] Servidor iniciado en http://192.168.4.1/");
}

void loop() {
  // HTTP
  server.handleClient();

  // Por si cambia la IP del AP (no suele pasar), refresco cada tanto
  static uint32_t t0 = 0;
  uint32_t t = millis();
  if (t - t0 > 3000) {
    t0 = t;
    refreshApIp();
    buildPayloads(); // OUT_W/OUT_I se mantienen al día
  }

  // I2C callbacks se manejan por interrupción (no hace falta nada aquí)
}
