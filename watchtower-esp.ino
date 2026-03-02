// ESP32 environment monitor - starting point

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println();
  Serial.println("ESP32 boot");
}

void loop() {
  Serial.println("alive");
  delay(2000);
}
