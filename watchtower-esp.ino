// ESP32 environment monitor
// refactor: pull all sensor readings into a single Reading struct,
// switch loop() to non-blocking millis() timing instead of delay().

#include <Wire.h>
#include <Adafruit_BMP280.h>
#include <DHT.h>

// --- Pins ---
#define MQ2_PIN     34
#define DHT_PIN     4
#define DHT_TYPE    DHT22
#define PIR_PIN     27
#define BUZZER_PIN  25
#define I2C_SDA     21
#define I2C_SCL     22

// --- Thresholds / intervals ---
const int  GAS_THRESHOLD = 2000;
const unsigned long SENSOR_INTERVAL_MS = 2000;
const unsigned long ALERT_COOLDOWN_MS  = 5UL * 60UL * 1000UL; // 5 min

// --- Globals ---
Adafruit_BMP280 bmp;
DHT dht(DHT_PIN, DHT_TYPE);

bool bmpOK = false;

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
  // prefer DHT, fall back to BMP if DHT didn't read
  if (!isnan(current.tempDht)) return current.tempDht;
  return current.tempBmp;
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

void printReadings() {
  Serial.printf("T=%.1fC H=%.0f%% P=%.1fhPa gas=%d motion=%s\n",
                bestTemp(), current.humidity, current.pressure,
                current.gas, current.motion ? "YES" : "no");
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

  Wire.begin(I2C_SDA, I2C_SCL);

  if (bmp.begin(0x76)) {
    bmpOK = true;
  } else {
    Serial.println("BMP280 not found at 0x76");
  }

  dht.begin();
}

void loop() {
  unsigned long now = millis();

  if (now - lastSensorRead >= SENSOR_INTERVAL_MS) {
    lastSensorRead = now;
    readSensors();
    printReadings();
    checkAlerts();
  }
}
