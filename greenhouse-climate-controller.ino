/*
  ESP32 SMART GREENHOUSE + SERVER UPLOAD
  --------------------------------------
  DHT11            -> GPIO 23
  Pump  (L293D IN) -> GPIO 22   (HIGH = ON, LOW = OFF)
  Fan   (L293D IN) -> GPIO 21   (HIGH = ON, LOW = OFF)
  Soil moisture AO -> GPIO 32   (ADC1 - works with WiFi)
  Light/IR sensor  -> GPIO 35   (ADC1 - works with WiFi)
  WS2812 x8 LEDs   -> GPIO 16   (grow light: white / green / pink)
  On-board LED     -> GPIO 2    (blinks when data is sent)

  LOGIC
    Light : sensor reads LOW (no sunlight)  -> grow light ON
    Soil  : moisture < 30 %                 -> pump ON  (off again at 40 %)
    Temp  : temperature > 38 C              -> fan ON   (off again below 36 C)
  Serial print every 2 s, upload to server every 10 s.
  Greenhouse control keeps working even if WiFi / server is down.

  DATA SENT (POST, x-www-form-urlencoded)
    api_key, sensor, location,
    value1 = temperature (C)
    value2 = humidity (%)
    value3 = soil moisture (%)
    value4 = light sensor raw (0-4095)
    value5 = pump        (1 = ON, 0 = OFF)
    value6 = fan         (1 = ON, 0 = OFF)
    value7 = grow light  (1 = ON, 0 = OFF)

  Libraries (Arduino Library Manager):
    - "DHT sensor library" by Adafruit (+ "Adafruit Unified Sensor")
    - "Adafruit NeoPixel" by Adafruit
*/

#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <DHT.h>
#include <Adafruit_NeoPixel.h>

// =================================================
//                  WIFI DETAILS
// =================================================
const char* ssid     = "YOUR_WIFI_NAME";
const char* password = "YOUR_WIFI_PASSWORD";

// =================================================
//                 SERVER DETAILS
// =================================================
String apiKeyValue    = "YOUR_API_KEY";
String sensorName     = "Greenhouse";
String sensorLocation = "YOUR_LOCATION";

// CHANGE THIS to your greenhouse endpoint
const char* serverURL = "http://YOUR_SERVER/post-esp-data.php";

const unsigned long SEND_INTERVAL = 5000;   // upload every 10 s

// =================================================
//                      PINS
// =================================================
#define DHT_PIN       23
#define PUMP_PIN      22
#define FAN_PIN       21
#define SOIL_PIN      32
#define LIGHT_PIN     35
#define LED_PIN       16
#define ON_Board_LED  2

#define DHT_TYPE       DHT11
#define NUM_LEDS       8
#define LED_BRIGHTNESS 120   // 0-255

DHT dht(DHT_PIN, DHT_TYPE);
Adafruit_NeoPixel growLight(NUM_LEDS, LED_PIN, NEO_GRB + NEO_KHZ800);

// =================================================
//                    SETTINGS
// =================================================
// Soil
const int SOIL_ON_PCT  = 30;     // pump ON below this
const int SOIL_OFF_PCT = 40;     // pump OFF at/above this
int SOIL_DRY = 4095;             // raw value in dry air  (calibrate)
int SOIL_WET = 1500;             // raw value in water    (calibrate)

// Pump safety
const unsigned long PUMP_MAX_ON = 10000;   // max 10 s per run
const unsigned long PUMP_REST   = 30000;   // then rest 30 s

// Temperature
const float TEMP_ON  = 38.0;
const float TEMP_OFF = 36.0;

// Light
int  LIGHT_THRESHOLD  = 2000;
int  LIGHT_HYSTERESIS = 150;
bool LIGHT_HIGH_MEANS_BRIGHT = false;   // "IR low = dark"; set false if opposite

const unsigned long LOOP_INTERVAL = 2000;  // DHT11 needs >= 2 s

// =================================================
//                     STATE
// =================================================
bool pumpOn = false, fanOn = false, lightOn = false;
bool pumpResting = false;
unsigned long pumpStartTime = 0, pumpRestStart = 0;
unsigned long lastLoop = 0, lastSendTime = 0, lastWifiRetry = 0;

float temperature = NAN, humidity = NAN;   // last good DHT values
int soilPct = 0;
int lightRaw = 0;

// =================================================
//                   GROW LIGHT
// =================================================
void growLightOn() {
  uint32_t pattern[3] = {
    growLight.Color(255, 255, 255),   // white
    growLight.Color(0, 255, 0),       // green
    growLight.Color(255, 0, 120)      // pink
  };
  for (int i = 0; i < NUM_LEDS; i++) growLight.setPixelColor(i, pattern[i % 3]);
  growLight.show();
}

void growLightOff() {
  growLight.clear();
  growLight.show();
}

// =================================================
//                     WIFI
// =================================================
void connectWiFi() {
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);
  Serial.print("Connecting to WiFi");

  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 15000) {
    digitalWrite(ON_Board_LED, !digitalRead(ON_Board_LED));
    delay(250);
    Serial.print(".");
  }
  Serial.println();
  digitalWrite(ON_Board_LED, LOW);

  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("WiFi Connected! IP: ");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("WiFi NOT connected - greenhouse runs offline, will keep retrying.");
  }
}

// =================================================
//                SEND TO SERVER
// =================================================
void sendDataToServer() {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("Upload skipped: WiFi disconnected");
    if (millis() - lastWifiRetry > 10000) {     // retry without blocking
      lastWifiRetry = millis();
      WiFi.disconnect();
      WiFi.begin(ssid, password);
      Serial.println("Retrying WiFi...");
    }
    return;
  }

  digitalWrite(ON_Board_LED, HIGH);

  WiFiClient client;
  HTTPClient http;
  http.begin(client, serverURL);
  http.addHeader("Content-Type", "application/x-www-form-urlencoded");

  String httpRequestData =
      "api_key="   + apiKeyValue +
      "&sensor="   + sensorName +
      "&location=" + sensorLocation +
      "&value1="   + String(temperature, 1) +
      "&value2="   + String(humidity, 0) +
      "&value3="   + String(soilPct) +
      "&value4="   + String(lightRaw) +
      "&value5="   + String(pumpOn  ? 1 : 0) +
      "&value6="   + String(fanOn   ? 1 : 0) +
      "&value7="   + String(lightOn ? 1 : 0);

  Serial.print("Upload_Data: ");
  Serial.println(httpRequestData);

  int httpResponseCode = http.POST(httpRequestData);
  Serial.print("Upload_ResponseCode: ");
  Serial.println(httpResponseCode);

  if (httpResponseCode > 0) {
    Serial.print("Server Response: ");
    Serial.println(http.getString());
  } else {
    Serial.println("Error sending data!");
  }

  http.end();
  digitalWrite(ON_Board_LED, LOW);
}

// =================================================
//                     SETUP
// =================================================
void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println();
  Serial.println("======================================");
  Serial.println("        SMART GREENHOUSE SYSTEM");
  Serial.println("======================================");

  pinMode(PUMP_PIN, OUTPUT);
  pinMode(FAN_PIN, OUTPUT);
  pinMode(ON_Board_LED, OUTPUT);
  digitalWrite(PUMP_PIN, LOW);
  digitalWrite(FAN_PIN, LOW);

  analogReadResolution(12);
  dht.begin();

  growLight.begin();
  growLight.setBrightness(LED_BRIGHTNESS);
  growLightOff();

  connectWiFi();
}

// =================================================
//                      LOOP
// =================================================
void loop() {
  unsigned long now = millis();

  // ---- Pump safety timer ----
  if (pumpOn && now - pumpStartTime >= PUMP_MAX_ON) {
    pumpOn = false;
    pumpResting = true;
    pumpRestStart = now;
    digitalWrite(PUMP_PIN, LOW);
    Serial.println("!! Pump max run time reached -> resting");
  }
  if (pumpResting && now - pumpRestStart >= PUMP_REST) pumpResting = false;

  // ---- Upload every SEND_INTERVAL ----
  if (now - lastSendTime >= SEND_INTERVAL && lastLoop != 0) {
    lastSendTime = now;
    sendDataToServer();
  }

  if (now - lastLoop < LOOP_INTERVAL && lastLoop != 0) return;
  lastLoop = now;

  // ---------- READ SENSORS ----------
  float t = dht.readTemperature();
  float h = dht.readHumidity();
  bool dhtOk = !(isnan(t) || isnan(h));
  if (dhtOk) { temperature = t; humidity = h; }

  int soilRaw = analogRead(SOIL_PIN);
  soilPct  = constrain(map(soilRaw, SOIL_DRY, SOIL_WET, 0, 100), 0, 100);
  lightRaw = analogRead(LIGHT_PIN);

  // ---------- LIGHT CONTROL ----------
  bool isDark;
  if (LIGHT_HIGH_MEANS_BRIGHT) {
    isDark = lightOn ? (lightRaw < LIGHT_THRESHOLD + LIGHT_HYSTERESIS)
                     : (lightRaw < LIGHT_THRESHOLD - LIGHT_HYSTERESIS);
  } else {
    isDark = lightOn ? (lightRaw > LIGHT_THRESHOLD - LIGHT_HYSTERESIS)
                     : (lightRaw > LIGHT_THRESHOLD + LIGHT_HYSTERESIS);
  }
  if (isDark != lightOn) {
    lightOn = isDark;
    if (lightOn) growLightOn(); else growLightOff();
  }

  // ---------- PUMP CONTROL ----------
  if (!pumpOn && !pumpResting && soilPct < SOIL_ON_PCT) {
    pumpOn = true;
    pumpStartTime = now;
  } else if (pumpOn && soilPct >= SOIL_OFF_PCT) {
    pumpOn = false;
  }
  digitalWrite(PUMP_PIN, pumpOn ? HIGH : LOW);

  // ---------- FAN CONTROL ----------
  if (dhtOk) {
    if (!fanOn && t > TEMP_ON)       fanOn = true;
    else if (fanOn && t < TEMP_OFF)  fanOn = false;
  }
  digitalWrite(FAN_PIN, fanOn ? HIGH : LOW);

  // ---------- SERIAL REPORT ----------
  Serial.println("=========================================");
  if (dhtOk) Serial.printf("Temperature : %.1f C      Humidity : %.0f %%\n", t, h);
  else       Serial.printf("Temperature : READ FAILED (last %.1f C, %.0f %%)\n", temperature, humidity);
  Serial.printf("Soil        : raw %4d  -> %3d %%  (%s)\n",
                soilRaw, soilPct, soilPct < SOIL_ON_PCT ? "DRY" : "OK");
  Serial.printf("Light       : raw %4d  -> %s\n", lightRaw, isDark ? "DARK" : "SUNLIGHT");
  Serial.println("-----------------------------------------");
  Serial.printf("PUMP        : %s\n", pumpOn ? "ON" : (pumpResting ? "OFF (resting)" : "OFF"));
  Serial.printf("FAN         : %s\n", fanOn ? "ON" : "OFF");
  Serial.printf("GROW LIGHT  : %s\n", lightOn ? "ON (white/green/pink)" : "OFF");
  Serial.printf("WIFI        : %s\n", WiFi.status() == WL_CONNECTED ? "CONNECTED" : "DISCONNECTED");
}