#include <WiFi.h>
#include <ArduinoOTA.h>
#include <WebServer.h>
#include <Wire.h>
#include <Adafruit_BMP280.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <DHT.h>
#include <WiFiClientSecure.h>
#include <UniversalTelegramBot.h>

// --- WiFi ---
const char* ssid = "Adnan safi";
const char* password = "adnan900";

// --- Telegram ---
const char* TELEGRAM_BOT_TOKEN = "8764286087:AAEqsW81joDMaP7F9f9W-_AXyJ2bFz-Yk2U";
const char* TELEGRAM_CHAT_ID   = "8188582135";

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

// --- Thresholds ---
const int  GAS_THRESHOLD = 2000;
const unsigned long ALERT_COOLDOWN_MS = 5UL * 60UL * 1000UL; // 5 min per alert type
const unsigned long SENSOR_INTERVAL_MS = 2000;
const unsigned long HISTORY_INTERVAL_MS = 30000;             // 30s per history bucket
const size_t HISTORY_LEN = 60;                               // 60 buckets => 30 min window

// --- Globals ---
Adafruit_BMP280 bmp;
Adafruit_SSD1306 display(OLED_W, OLED_H, &Wire, -1);
DHT dht(DHT_PIN, DHT_TYPE);
WebServer server(80);
WiFiClientSecure tgClient;
UniversalTelegramBot bot(TELEGRAM_BOT_TOKEN, tgClient);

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

// Ring buffer for chart history
struct HistPoint { float tempC; float hum; float pressure; int gas; bool motion; unsigned long ts; };
HistPoint history[HISTORY_LEN];
size_t histHead = 0;
size_t histCount = 0;
unsigned long lastHistory = 0;

bool armed = true; // when true, motion triggers Telegram alert
unsigned long lastSensorRead = 0;
unsigned long lastGasAlert = 0;
unsigned long lastMotionAlert = 0;

// Cross-task alert flags (main loop sets, telegram task drains)
volatile bool pendingAlertGas = false;
volatile bool pendingAlertMotion = false;
volatile int pendingAlertGasValue = 0;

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

void pushHistory() {
  HistPoint p;
  p.tempC = bestTemp();
  p.hum = current.humidity;
  p.pressure = current.pressure;
  p.gas = current.gas;
  p.motion = current.motion;
  p.ts = current.ts;
  history[histHead] = p;
  histHead = (histHead + 1) % HISTORY_LEN;
  if (histCount < HISTORY_LEN) histCount++;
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
      pendingAlertGasValue = current.gas;
      pendingAlertGas = true;
    }
  }
  if (current.motion && armed) {
    if (now - lastMotionAlert > ALERT_COOLDOWN_MS) {
      lastMotionAlert = now;
      buzzPattern(1, 60, 0);
      pendingAlertMotion = true;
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
canvas{background:#141a26;border:1px solid #1f2937;border-radius:12px;width:100%;height:180px;display:block}
.charts{display:grid;grid-template-columns:repeat(auto-fit,minmax(380px,1fr));gap:16px}
.chart-wrap h3{margin:0 0 6px;font-size:13px;font-weight:500;color:#cbd5e1}
.chart-wrap .legend{font-size:11px;color:#8a96a8;margin-bottom:6px}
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

<div class="charts">
  <div class="chart-wrap"><h3>Temperature (°C)</h3><canvas id="ch-temp"></canvas></div>
  <div class="chart-wrap"><h3>Humidity (%)</h3><canvas id="ch-hum"></canvas></div>
  <div class="chart-wrap"><h3>Pressure (hPa)</h3><canvas id="ch-pres"></canvas></div>
  <div class="chart-wrap"><h3>Gas (MQ2 raw) <span class="legend">— red dashed = threshold</span></h3><canvas id="ch-gas"></canvas></div>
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
    const h=d.history;
    drawSeries('ch-temp', h.map(p=>p.t),  '#10b981');
    drawSeries('ch-hum',  h.map(p=>p.h),  '#3b82f6');
    drawSeries('ch-pres', h.map(p=>p.p),  '#a78bfa');
    drawSeries('ch-gas',  h.map(p=>p.g),  '#f59e0b', d.gasThreshold);
  }catch(e){$('sub').textContent='lost connection';}
}
function drawSeries(id, values, color, threshold){
  const c=$(id),ctx=c.getContext('2d');
  const w=c.clientWidth,hh=c.clientHeight;c.width=w;c.height=hh;
  ctx.clearRect(0,0,w,hh);
  const pad=28;
  const finite=values.filter(v=>isFinite(v));
  if(!finite.length){
    ctx.fillStyle='#6b7280';ctx.font='12px system-ui';
    ctx.fillText('collecting data...',pad,hh/2);
    return;
  }
  let lo=Math.min(...finite), hi=Math.max(...finite);
  if(threshold!==undefined){hi=Math.max(hi,threshold);lo=Math.min(lo,0);}
  if(hi-lo<0.5)hi=lo+1;
  const span=hi-lo;
  lo-=span*0.08; hi+=span*0.08;
  const x=i=>pad+i*(w-2*pad)/(values.length-1||1);
  const y=v=>hh-pad-(v-lo)/(hi-lo)*(hh-2*pad);
  // axes
  ctx.strokeStyle='#1f2937';ctx.lineWidth=1;
  ctx.beginPath();ctx.moveTo(pad,pad);ctx.lineTo(pad,hh-pad);ctx.lineTo(w-pad,hh-pad);ctx.stroke();
  // y labels
  ctx.fillStyle='#6b7280';ctx.font='10px system-ui';
  ctx.fillText(hi.toFixed(1),2,pad+8);
  ctx.fillText(lo.toFixed(1),2,hh-pad);
  // threshold
  if(threshold!==undefined){
    ctx.strokeStyle='#ef4444';ctx.setLineDash([4,4]);ctx.beginPath();
    ctx.moveTo(pad,y(threshold));ctx.lineTo(w-pad,y(threshold));ctx.stroke();ctx.setLineDash([]);
  }
  // line
  ctx.strokeStyle=color;ctx.lineWidth=2;ctx.beginPath();
  let started=false;
  values.forEach((v,i)=>{
    if(!isFinite(v))return;
    const X=x(i),Y=y(v);
    if(!started){ctx.moveTo(X,Y);started=true;}else ctx.lineTo(X,Y);
  });
  ctx.stroke();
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
  json += "\"uptime\":" + String(millis()) + ",";
  json += "\"history\":[";
  for (size_t i = 0; i < histCount; i++) {
    size_t idx = (histHead + HISTORY_LEN - histCount + i) % HISTORY_LEN;
    HistPoint& p = history[idx];
    if (i) json += ",";
    json += "{\"t\":" + (isnan(p.tempC) ? String("null") : String(p.tempC, 2));
    json += ",\"h\":" + (isnan(p.hum) ? String("null") : String(p.hum, 1));
    json += ",\"p\":" + (isnan(p.pressure) ? String("null") : String(p.pressure, 1));
    json += ",\"g\":" + String(p.gas) + "}";
  }
  json += "]}";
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

// ---------- Telegram polling (runs on core 0 in its own task) ----------

void telegramTask(void* param) {
  // Wait a bit so WiFi is fully up before first SSL handshake
  vTaskDelay(pdMS_TO_TICKS(3000));
  while (true) {
    if (WiFi.status() == WL_CONNECTED &&
        String(TELEGRAM_BOT_TOKEN).indexOf("PUT_") < 0) {
      // 1. Drain pending alerts first
      if (pendingAlertGas) {
        pendingAlertGas = false;
        bot.sendMessage(TELEGRAM_CHAT_ID,
          "⚠️ Gas alert! MQ2=" + String(pendingAlertGasValue) +
          " (threshold " + String(GAS_THRESHOLD) + ")", "");
      }
      if (pendingAlertMotion) {
        pendingAlertMotion = false;
        bot.sendMessage(TELEGRAM_CHAT_ID, "🚶 Motion detected (system armed)", "");
      }
      // 2. Poll for incoming commands
      int n = bot.getUpdates(bot.last_message_received + 1);
      while (n) {
        for (int i = 0; i < n; i++) {
          String chat = String(bot.messages[i].chat_id);
          String text = bot.messages[i].text;
          if (text == "/status" || text == "/readings") {
            String r = "T: " + fmt(bestTemp()) + "C  H: " + fmt(current.humidity, 0) + "%\n";
            r += "P: " + fmt(current.pressure, 0) + " hPa\n";
            r += "Gas: " + String(current.gas) + (current.gas > GAS_THRESHOLD ? " ALERT" : "") + "\n";
            r += "Motion: " + String(current.motion ? "YES" : "no") + "\n";
            r += "Armed: " + String(armed ? "yes" : "no");
            bot.sendMessage(chat, r, "");
          } else if (text == "/arm")    { armed = true;  bot.sendMessage(chat, "Armed", ""); }
          else if (text == "/disarm")   { armed = false; bot.sendMessage(chat, "Disarmed", ""); }
          else if (text == "/buzz")     { buzzPattern(2, 80, 80); bot.sendMessage(chat, "Beeped", ""); }
          else if (text == "/start" || text == "/help") {
            bot.sendMessage(chat, "/status /arm /disarm /buzz", "");
          }
        }
        n = bot.getUpdates(bot.last_message_received + 1);
      }
    }
    vTaskDelay(pdMS_TO_TICKS(2000)); // poll every 2s, but doesn't block loop()
  }
}

// ---------- Setup / Loop ----------

void setup() {
  Serial.begin(115200);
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
  Serial.println("\nWiFi: " + WiFi.localIP().toString());

  ArduinoOTA.setHostname("esp32-adnan");
  ArduinoOTA.begin();

  tgClient.setInsecure(); // skip CA verification; Telegram API uses LetsEncrypt and we operate on a trusted LAN

  server.on("/",          handleRoot);
  server.on("/api/state", handleState);
  server.on("/api/arm",   HTTP_POST, handleArm);
  server.on("/api/buzz",  HTTP_POST, handleBuzz);
  server.begin();

  buzzPattern(2, 60, 60); // boot chime

  // Telegram on core 0 (Arduino loop runs on core 1) so SSL handshakes don't starve the web server
  xTaskCreatePinnedToCore(telegramTask, "telegram", 8192, NULL, 1, NULL, 0);

  Serial.println("Ready");
}

void loop() {
  ArduinoOTA.handle();
  server.handleClient();

  unsigned long now = millis();

  if (now - lastSensorRead >= SENSOR_INTERVAL_MS) {
    lastSensorRead = now;
    readSensors();
    updateOLED();
    checkAlerts();
  }

  if (now - lastHistory >= HISTORY_INTERVAL_MS) {
    lastHistory = now;
    pushHistory();
  }
}
