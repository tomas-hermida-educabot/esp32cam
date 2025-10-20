#include <Wire.h>
#include <string.h>

#define SLAVE_ADDR 0x08  // Dirección I²C del esclavo (ESP32-CAM)

// Lee un payload corto del esclavo ('W' o 'I').
// Patrón robusto: mando el comando -> STOP -> leo una vez y descarto (cebo)
// -> pequeña espera -> leo de nuevo (real) hasta '\0'.
bool pedirPayload(char cmd, char* buffer, size_t maxLen) {
  memset(buffer, 0, maxLen);   // limpio el buffer de destino

  // 1) Enviar el comando al esclavo y cerrar con STOP para que procese onReceive
  Wire.beginTransmission(SLAVE_ADDR);
  Wire.write((uint8_t)cmd);
  uint8_t err = Wire.endTransmission();   // STOP
  if (err != 0) {
    Serial.print("[I2C] endTransmission err="); 
    Serial.println(err);
    return false;
  }

  // 2) Lectura "cebo": algunos ESP32 pueden devolver el dato anterior la 1ª vez
  (void)Wire.requestFrom((int)SLAVE_ADDR, (int)maxLen, (int)true);
  while (Wire.available()) (void)Wire.read();  // descarto todo

  // 3) Ventana breve y lectura real
  delay(2);
  int n = Wire.requestFrom((int)SLAVE_ADDR, (int)maxLen, (int)true);
  if (n <= 0) return false;

  // 4) Copio al buffer hasta encontrar el terminador nulo '\0'
  size_t i = 0;
  while (Wire.available() && i < maxLen - 1) {
    char c = Wire.read();
    if (c == '\0') break;
    buffer[i++] = c;
  }
  buffer[i] = '\0';
  return i > 0;
}

void setup() {
  Serial.begin(115200);
  Wire.begin();            // UNO: SDA=A4, SCL=A5
  Wire.setClock(100000);   // 100 kHz
  delay(1200);             // tiempo para que el esclavo arranque
  Serial.println("UNO maestro: pidiendo 'W' y 'I' y concatenando en un solo mensaje");
}

void loop() {
  char msgW[64];       // "WS<ssid>WSWP<pass>WP"
  char msgI[24];       // "WI<ip>WI"
  char combinado[160]; // "WS<ssid>WSWP<pass>WPWI<ip>WI"

  bool okW = pedirPayload('W', msgW, sizeof(msgW));
  bool okI = pedirPayload('I', msgI, sizeof(msgI));

  if (okW && okI) {
    // Formato final requerido: WS<ssid>WSWP<password>WPWI<ip>WI
    // Como msgW ya contiene la primera parte y msgI la segunda, concateno.
    snprintf(combinado, sizeof(combinado), "%s%s", msgW, msgI);
    Serial.println(combinado);
    Serial.println("----");
  } else {
    if (!okW) Serial.println("[WARN] Error leyendo 'W'");
    if (!okI) Serial.println("[WARN] Error leyendo 'I'");
    Serial.println("----");
  }

  delay(2000);
}
