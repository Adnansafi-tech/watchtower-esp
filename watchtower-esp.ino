// ESP32 environment monitor
// MQ2 gas sensor + buzzer + HC-SR501 PIR motion sensor.

#define MQ2_PIN     34
#define PIR_PIN     27
#define BUZZER_PIN  25

const int GAS_THRESHOLD = 2000;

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
}

void loop() {
  int gas = analogRead(MQ2_PIN);
  bool motion = digitalRead(PIR_PIN) == HIGH;

  Serial.printf("gas=%d motion=%s\n", gas, motion ? "YES" : "no");

  if (gas > GAS_THRESHOLD) {
    buzzPattern(3, 120, 80);
  }
  if (motion) {
    buzz(60);
  }

  delay(2000);
}
