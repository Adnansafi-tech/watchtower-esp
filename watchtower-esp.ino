// ESP32 environment monitor
// MQ2 gas + buzzer + PIR motion + DHT22 temperature/humidity.

#include <DHT.h>

#define MQ2_PIN     34
#define DHT_PIN     4
#define DHT_TYPE    DHT22
#define PIR_PIN     27
#define BUZZER_PIN  25

const int GAS_THRESHOLD = 2000;

DHT dht(DHT_PIN, DHT_TYPE);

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

  dht.begin();
}

void loop() {
  float humidity = dht.readHumidity();
  float tempDht  = dht.readTemperature();
  int   gas      = analogRead(MQ2_PIN);
  bool  motion   = digitalRead(PIR_PIN) == HIGH;

  Serial.printf("T=%.1fC H=%.0f%% gas=%d motion=%s\n",
                tempDht, humidity, gas, motion ? "YES" : "no");

  if (gas > GAS_THRESHOLD) {
    buzzPattern(3, 120, 80);
  }
  if (motion) {
    buzz(60);
  }

  delay(2000);
}
