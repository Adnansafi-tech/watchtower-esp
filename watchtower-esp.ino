// ESP32 environment monitor
// add an "armed" mode + a buzzer test button. when disarmed, motion
// is reported but doesn't trigger any alerts.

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

bool armed = true; // when true, motion triggers an alert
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
  display.printf("PIR:%s  %s", current.motion ? "YES" : "no ", armed ? "ARMED" : "off");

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
  if (current.motion && armed) {
    if (now - lastMotionAlert > ALERT_COOLDOWN_MS) {
      lastMotionAlert = now;
      buzzPattern(1, 60, 0);
      Serial.println("ALERT motion");
    }
  }
}

// ---------- Web dashboard ----------

const char INDEX_HTML[] PROGMEM = R"HTML(
<!doctype html>
<html><head><meta charset="utf-8"/><meta name="viewport" content="width=device-width,initial-scale=1"/>
<title>ESP32 Monitor</title>
<style>
:root{color-scheme:dark}
body{font-family:system-ui,sans-serif;background:#0b0f17;color:#e8eef7;margin:0;padding:24px;max-width:980px;margin:auto}
h1{margin:0 0 8px;font-weight:600}
.sub{color:#8a96a8;margin-bottom:24px}
.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(180px,1fr));gap:12px;margin-bottom:24px}
.card{background:#141a26;border:1px solid #1f2937;border-radius:12px;padding:16px}
.card .lbl{color:#8a96a8;font-size:12px;text-transform:uppercase;letter-spacing:.06em}
.card .val{font-size:28px;font-weight:600;margin-top:4px}
.card.alert{border-color:#ef4444;background:#2a1414}
.card.ok{border-color:#10b981}
.row{display:flex;gap:12px;flex-wrap:wrap;align-items:center}
button{background:#1f2937;color:#e8eef7;border:1px solid #374151;border-radius:8px;padding:8px 14px;cursor:pointer;font-size:14px}
button:hover{background:#374151}
button.on{background:#10b981;border-color:#10b981;color:#06281e}
</style></head>
<body>
<h1>ESP32 Environment Monitor</h1>
<div class="sub" id="sub">connecting...</div>

<div class="grid">
  <div class="card" id="c-temp"><div class="lbl">Temperature</div><div class="val"><span id="temp">--</span> °C</div></div>
  <div class="card" id="c-hum"><div class="lbl">Humidity</div><div class="val"><span id="hum">--</span> %</div></div>
  <div class="card"><div class="lbl">Pressure</div><div class="val"><span id="pres">--</span> hPa</div></div>
  <div class="card" id="c-gas"><div class="lbl">Gas (MQ2)</div><div class="val"><span id="gas">--</span></div></div>
  <div class="card" id="c-pir"><div class="lbl">Motion</div><div class="val"><span id="pir">--</span></div></div>
</div>

<div class="row" style="margin-bottom:16px">
  <button id="armBtn">...</button>
  <button id="buzzBtn">Test buzzer</button>
</div>

<script>
const $=id=>document.getElementById(id);
async function refresh(){
  try{
    const r=await fetch('/api/state');
    const d=await r.json();
    $('temp').textContent=isFinite(d.temp)?d.temp.toFixed(1):'--';
    $('hum').textContent=isFinite(d.hum)?d.hum.toFixed(0):'--';
    $('pres').textContent=isFinite(d.pres)?d.pres.toFixed(0):'--';
    $('gas').textContent=d.gas;
    $('pir').textContent=d.motion?'DETECTED':'clear';
    $('c-gas').className='card '+(d.gas>d.gasThreshold?'alert':'ok');
    $('c-pir').className='card '+(d.motion?'alert':'ok');
    $('armBtn').textContent=d.armed?'Armed (click to disarm)':'Disarmed (click to arm)';
    $('armBtn').className=d.armed?'on':'';
    $('sub').textContent='IP '+d.ip+' • uptime '+Math.floor(d.uptime/1000)+'s';
  }catch(e){$('sub').textContent='lost connection';}
}
$('armBtn').onclick=async()=>{await fetch('/api/arm',{method:'POST'});refresh();};
$('buzzBtn').onclick=()=>fetch('/api/buzz',{method:'POST'});
setInterval(refresh,2000);refresh();
</script></body></html>
)HTML";

void handleRoot() {
  server.send_P(200, "text/html", INDEX_HTML);
}

void handleState() {
  String json = "{";
  json += "\"temp\":" + (isnan(bestTemp()) ? String("null") : String(bestTemp(), 2)) + ",";
  json += "\"hum\":"  + (isnan(current.humidity) ? String("null") : String(current.humidity, 1)) + ",";
  json += "\"pres\":" + (isnan(current.pressure) ? String("null") : String(current.pressure, 1)) + ",";
  json += "\"gas\":"  + String(current.gas) + ",";
  json += "\"motion\":" + String(current.motion ? "true" : "false") + ",";
  json += "\"armed\":" + String(armed ? "true" : "false") + ",";
  json += "\"gasThreshold\":" + String(GAS_THRESHOLD) + ",";
  json += "\"ip\":\"" + WiFi.localIP().toString() + "\",";
  json += "\"uptime\":" + String(millis());
  json += "}";
  server.send(200, "application/json", json);
}

void handleArm() {
  armed = !armed;
  server.send(200, "application/json", String("{\"armed\":") + (armed ? "true" : "false") + "}");
}

void handleBuzz() {
  buzzPattern(2, 80, 80);
  server.send(200, "application/json", "{\"ok\":true}");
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

  server.on("/",          handleRoot);
  server.on("/api/state", handleState);
  server.on("/api/arm",   HTTP_POST, handleArm);
  server.on("/api/buzz",  HTTP_POST, handleBuzz);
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
