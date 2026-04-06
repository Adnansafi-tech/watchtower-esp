// ESP32 environment monitor
// add a tiny web server with a /api/state JSON endpoint so I can
// pull readings from another machine.

#include <WiFi.h>
#include <WebServer.h>
#include <Wire.h>
#include <Adafruit_BMP280.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <DHT.h>

// --- WiFi ---
const char* ssid = "Adnan safi";
const char* password = "adnan900";

// --- Pins ---
#define MQ2_PIN     34
#define DHT_PIN     4
#define DHT_TYPE    DHT22
#define PIR_PIN     27
#define BUZZER_PIN  25
#define OLED_SDA    21
#define OLED_SCL    22

// --- OLED ---
#define OLED_W 128
#define OLED_H 64
#define OLED_ADDR 0x3C

// --- Thresholds / intervals ---
const int  GAS_THRESHOLD = 2000;
const unsigned long SENSOR_INTERVAL_MS = 2000;
const unsigned long ALERT_COOLDOWN_MS  = 5UL * 60UL * 1000UL;

// --- Globals ---
Adafruit_BMP280 bmp;
Adafruit_SSD1306 display(OLED_W, OLED_H, &Wire, -1);
DHT dht(DHT_PIN, DHT_TYPE);
WebServer server(80);

bool bmpOK = false;
bool oledOK = false;

struct Reading {
  float tempBmp;
  float pressure;
  float tempDht;
  float humidity;
  int gas;
  bool motion;
  unsigned long ts;
};
Reading current{NAN, NAN, NAN, NAN, 0, false, 0};

unsigned long lastSensorRead = 0;
unsigned long lastGasAlert = 0;
unsigned long lastMotionAlert = 0;

// ---------- Helpers ----------

void buzz(unsigned int ms) {
  digitalWrite(BUZZER_PIN, HIGH);
  delay(ms);
  digitalWrite(BUZZER_PIN, LOW);
}

void buzzPattern(int beeps, unsigned int onMs, unsigned int offMs) {
  for (int i = 0; i < beeps; i++) {
    digitalWrite(BUZZER_PIN, HIGH);
    delay(onMs);
    digitalWrite(BUZZER_PIN, LOW);
    if (i < beeps - 1) delay(offMs);
  }
}

String fmt(float v, int decimals = 1) {
  if (isnan(v)) return "--";
  return String(v, decimals);
}

void readSensors() {
  if (bmpOK) {
    current.tempBmp = bmp.readTemperature();
    current.pressure = bmp.readPressure() / 100.0F;
  }
  current.humidity = dht.readHumidity();
  current.tempDht = dht.readTemperature();
  current.gas = analogRead(MQ2_PIN);
  current.motion = digitalRead(PIR_PIN) == HIGH;
  current.ts = millis();
}

float bestTemp() {
  if (!isnan(current.tempDht)) return current.tempDht;
  return current.tempBmp;
}

void updateOLED() {
  if (!oledOK) return;
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);

  display.setCursor(0, 0);
  display.print("IP ");
  display.println(WiFi.localIP());

  display.setCursor(0, 12);
  display.printf("T:%s C  H:%s%%\n", fmt(bestTemp()).c_str(), fmt(current.humidity, 0).c_str());

  display.setCursor(0, 24);
  display.printf("P:%s hPa\n", fmt(current.pressure, 0).c_str());

  display.setCursor(0, 36);
  display.printf("Gas:%4d %s\n", current.gas, current.gas > GAS_THRESHOLD ? "!!" : "  ");

  display.setCursor(0, 48);
  display.printf("PIR:%s", current.motion ? "YES" : "no ");

  display.display();
}

void checkAlerts() {
  unsigned long now = millis();
  if (current.gas > GAS_THRESHOLD) {
    buzzPattern(3, 120, 80);
    if (now - lastGasAlert > ALERT_COOLDOWN_MS) {
      lastGasAlert = now;
      Serial.printf("ALERT gas=%d\n", current.gas);
    }
  }
  if (current.motion) {
    if (now - lastMotionAlert > ALERT_COOLDOWN_MS) {
      lastMotionAlert = now;
      buzz(60);
      Serial.println("ALERT motion");
    }
  }
}

// ---------- Web ----------

void handleState() {
  String json = "{";
  json += "\"temp\":" + (isnan(bestTemp()) ? String("null") : String(bestTemp(), 2)) + ",";
  json += "\"hum\":"  + (isnan(current.humidity) ? String("null") : String(current.humidity, 1)) + ",";
  json += "\"pres\":" + (isnan(current.pressure) ? String("null") : String(current.pressure, 1)) + ",";
  json += "\"gas\":"  + String(current.gas) + ",";
  json += "\"motion\":" + String(current.motion ? "true" : "false") + ",";
  json += "\"gasThreshold\":" + String(GAS_THRESHOLD) + ",";
  json += "\"ip\":\"" + WiFi.localIP().toString() + "\",";
  json += "\"uptime\":" + String(millis());
  json += "}";
  server.send(200, "application/json", json);
}

// ---------- Setup / Loop ----------

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println();
  Serial.println("ESP32 boot");

  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);
  pinMode(PIR_PIN, INPUT);

  Wire.begin(OLED_SDA, OLED_SCL);

  if (display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR)) {
    oledOK = true;
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);
    display.setCursor(0, 0);
    display.println("Booting...");
    display.display();
  } else {
    Serial.println("OLED not found");
  }

  if (bmp.begin(0x76)) {
    bmpOK = true;
  } else {
    Serial.println("BMP280 not found at 0x76");
  }

  dht.begin();

  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println();
  Serial.println("WiFi: " + WiFi.localIP().toString());

  server.on("/api/state", handleState);
  server.begin();

  buzzPattern(2, 60, 60); // boot chime

  Serial.println("Ready");
}

void loop() {
  server.handleClient();

  unsigned long now = millis();

  if (now - lastSensorRead >= SENSOR_INTERVAL_MS) {
    lastSensorRead = now;
    readSensors();
    updateOLED();
    checkAlerts();
  }
}
