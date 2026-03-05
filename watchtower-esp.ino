// ESP32 environment monitor
// hooked up MQ2 gas sensor on GPIO34 (analog) and a buzzer on GPIO25.
// if the analog reading goes above the threshold the buzzer beeps.

#define MQ2_PIN     34
#define BUZZER_PIN  25

const int GAS_THRESHOLD = 2000;

void buzz(unsigned int ms) {
  digitalWrite(BUZZER_PIN, HIGH);
  delay(ms);
  digitalWrite(BUZZER_PIN, LOW);
}

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println();
  Serial.println("ESP32 boot");

  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);
}

void loop() {
  int gas = analogRead(MQ2_PIN);
  Serial.print("gas=");
  Serial.println(gas);

  if (gas > GAS_THRESHOLD) {
    buzz(150);
  }

  delay(2000);
}
