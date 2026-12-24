# Greenhouse Climate Controller

Controls watering, cooling and grow lights in a small greenhouse and sends the readings to a server.

**Board:** ESP32 Dev Module

## Photos

![Greenhouse Climate Controller photo](images/photo.png)

## Circuit diagram

![Greenhouse Climate Controller circuit diagram](images/circuit.png)

## How it works

- The pump runs below 30% soil moisture and stops at 40%.
- The fan runs above 38 C and stops below 36 C.
- The grow light turns on when there is no sunlight.
- It keeps working when WiFi is down.

## Wiring

| Part | Part pin | GPIO |
|---|---|---|
| DHT11 | DATA | 23 |
| Pump through L293D | IN | 22 |
| Fan through L293D | IN | 21 |
| Soil moisture sensor | AO | 32 |
| Light sensor | OUT | 35 |
| WS2812 grow light, 8 LEDs | DIN | 16 |

Also connect power and ground for every part.

## Libraries

Use the esp32 board package by Espressif, version 3.x.

Install these from the Arduino Library Manager:

- DHT sensor library (Adafruit)
- Adafruit Unified Sensor
- Adafruit NeoPixel

## Setup

1. Open [`greenhouse-climate-controller.ino`](greenhouse-climate-controller.ino) in the Arduino IDE and choose the board.
2. Replace these values in the code with your own:
   - `YOUR_WIFI_NAME`
   - `YOUR_WIFI_PASSWORD`
   - `YOUR_API_KEY`
   - `http://YOUR_SERVER/post-esp-data.php`
   - `YOUR_LOCATION`
3. Upload the sketch and open the Serial Monitor to check that it starts.
