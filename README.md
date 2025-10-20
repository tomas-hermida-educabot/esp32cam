# ESP32-CAM + Arduino UNO (I²C) — README

Proyecto para **provisionar y streamear** con una ESP32-CAM y un Arduino UNO.

## ¿Qué hace?

- **ESP32-CAM**
  - Levanta un **Access Point (AP)** propio:  
    **SSID** = `EBCAM000000` con sufijo dinámico: se reemplazan los **últimos 6** por los **últimos 3 bytes** de la MAC (en HEX, mayúsculas). Ej.: `EBCAMD14078`.  
    **PASS** = `nd6OJtRn1EB` (editable en código).
  - Expone un **servidor HTTP**:
    - `GET /` → página mínima (fondo negro) que muestra el streaming.
    - `GET /stream` → **MJPEG** (multipart/x-mixed-replace) en vivo.
  - Actúa como **esclavo I²C (0x08)** y responde dos comandos:
    - `'W'` → `WS<ssid>WSWP<password>WP`
    - `'I'` → `WI<ip>WI`
  - La IP del AP se lee con `WiFi.softAPIP()` (por defecto, **192.168.4.1**). Si se usa `WiFi.softAPConfig(...)`, reporta la IP configurada.

- **Arduino UNO (maestro)**
  - Envía `'W'` y `'I'` por I²C a la ESP32-CAM, **lee** ambos payloads (C-strings con `'\0'`) y **concatena**:
    ```
    WS<ssid>WSWP<password>WPWI<ip>WI
    ```
  - Imprime el mensaje largo por Serial cada 2 s (patrón robusto con “lectura cebo” para evitar off-by-one del core ESP32).

---

## Estructura del repo

- `esp32cam_slave_stream/` — **ESP32-CAM**
  - AP con SSID dinámica por MAC + servidor HTTP (stream) + esclavo I²C.
  - Endpoints: `/` (html mínimo), `/stream` (MJPEG).
- `arduino_master/` — **Arduino UNO**
  - Maestro I²C que pide `'W'`/`'I'`, concatena y muestra `WS…WPWI…WI`.

---

## Cableado

**I²C (3.3 V en líneas SDA/SCL):**

| Señal | Arduino UNO | ESP32-CAM |
|------:|:------------|:----------|
| SDA   | A4          | GPIO 14   |
| SCL   | A5          | GPIO 15   |
| GND   | GND         | GND       |

> Recomendado: pull-ups de **4.7 kΩ** a **3.3 V** en SDA/SCL (no a 5 V).

---

## Protocolo I²C

- Dirección esclavo: **0x08** (7-bit).
- Comandos:
  - `W` → `WS<ssid>WSWP<password>WP`
  - `I` → `WI<ip>WI`
- Formato: **ASCII** sin guiones bajos, **terminado en `'\0'`**.

---

## Streaming

1. Conectarse al Wi-Fi del AP de la cámara (SSID `EBCAMxxxxxx`, PASS `nd6OJtRn1EB`).
2. Abrir en el navegador: `http://192.168.4.1/` (o la IP que configures).
3. El `<img src="/stream">` muestra el video MJPEG en vivo.

---

## Ejemplo de salida (UNO)

```
WSEBCAMD14078WSWPnd6OJtRn1EBWPWI192.168.4.1WI
----
```
