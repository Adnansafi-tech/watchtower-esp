// ESP32 environment monitor
// MQ2 gas + buzzer + PIR motion + DHT22 + BMP280 pressure (I2C).

#include <Wire.h>
#include <Adafruit_BMP280.h>
#include <DHT.h>

#define MQ2_PIN     34
#define DHT_PIN     4
#define DHT_TYPE    DHT22
#define PIR_PIN     27
#define BUZZER_PIN  25
#define I2C_SDA     21
#define I2C_SCL     22

const int GAS_THRESHOLD = 2000;

Adafruit_BMP280 bmp;
DHT dht(DHT_PIN, DHT_TYPE);

bool bmpOK = false;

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

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println();
  Serial.println("ESP32 boot");

  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);
  pinMode(PIR_PIN, INPUT);

  Wire.begin(I2C_SDA, I2C_SCL);

  // some BMP280 modules ship at 0x76, others at 0x77
  if (bmp.begin(0x76)) {
    bmpOK = true;
  } else {
    Serial.println("BMP280 not found at 0x76");
  }

  dht.begin();
}

void loop() {
  float humidity = dht.readHumidity();
  float tempDht  = dht.readTemperature();
  float tempBmp  = NAN;
  float pressure = NAN;
  if (bmpOK) {
    tempBmp  = bmp.readTemperature();
    pressure = bmp.readPressure() / 100.0F; // Pa -> hPa
  }
  int   gas      = analogRead(MQ2_PIN);
  bool  motion   = digitalRead(PIR_PIN) == HIGH;

  Serial.printf("T=%.1fC H=%.0f%% P=%.1fhPa gas=%d motion=%s\n",
                tempDht, humidity, pressure, gas, motion ? "YES" : "no");

  if (gas > GAS_THRESHOLD) {
    buzzPattern(3, 120, 80);
  }
  if (motion) {
    buzz(60);
  }

  delay(2000);
}
