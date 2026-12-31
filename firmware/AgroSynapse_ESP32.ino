/*
  AgroSynapse Multi-Sensor Based Intelligent Irrigation System
  ESP32 + soil moisture (GPIO34) + DHT11 (GPIO27) + relay (GPIO26)
  Live readings are sent as JSON over USB Serial for the GitHub Pages OLED-style monitor.
  No physical OLED module is required.
*/

#include <WiFi.h>
#include <WebServer.h>
#include <DHT.h>

#define SOIL_PIN 34
#define DHT_PIN 27
#define DHT_TYPE DHT11
#define RELAY_PIN 26

// CHANGE THESE after measuring your own sensor in dry and wet soil.
const int SOIL_DRY_RAW = 3000;
const int SOIL_WET_RAW = 1200;

// Many relay boards are active LOW. Change to false if yours is active HIGH.
const bool RELAY_ACTIVE_LOW = true;

// Optional home Wi-Fi. Leave blank to use the AgroSynapse access point only.
const char* WIFI_SSID = "";
const char* WIFI_PASSWORD = "";

const char* AP_SSID = "AgroSynapse";
const char* AP_PASSWORD = "Agro12345";

DHT dht(DHT_PIN, DHT_TYPE);
WebServer server(80);

bool autoMode = true;
bool pumpOn = false;
int moistureThreshold = 30;
float temperatureC = NAN;
float humidityRH = NAN;
int soilRaw = 0;
int soilPercent = 0;
unsigned long lastDhtRead = 0;
unsigned long lastSerialPublish = 0;
String serialCommand;
unsigned long pumpStartedAt = 0;
unsigned long lastPumpStoppedAt = 0;
const unsigned long MAX_PUMP_RUN_MS = 15000; // safety cut-off
const unsigned long PUMP_COOLDOWN_MS = 30000;

String jsonStatus() {
  String t = isnan(temperatureC) ? "null" : String(temperatureC, 1);
  String h = isnan(humidityRH) ? "null" : String(humidityRH, 1);
  String json = "{";
  json += "\"soilRaw\":" + String(soilRaw) + ",";
  json += "\"soilPercent\":" + String(soilPercent) + ",";
  json += "\"temperature\":" + t + ",";
  json += "\"humidity\":" + h + ",";
  json += "\"pumpOn\":" + String(pumpOn ? "true" : "false") + ",";
  json += "\"mode\":\"" + String(autoMode ? "AUTO" : "MANUAL") + "\",";
  json += "\"threshold\":" + String(moistureThreshold) + ",";
  json += "\"ip\":\"" + WiFi.softAPIP().toString() + "\"";
  json += "}";
  return json;
}

void setPump(bool on) {
  pumpOn = on;
  digitalWrite(RELAY_PIN, (on == RELAY_ACTIVE_LOW) ? LOW : HIGH);
  if (on) pumpStartedAt = millis();
  else lastPumpStoppedAt = millis();
}

void readSensors() {
  soilRaw = analogRead(SOIL_PIN);
  soilPercent = constrain(map(soilRaw, SOIL_DRY_RAW, SOIL_WET_RAW, 0, 100), 0, 100);

  if (millis() - lastDhtRead >= 2200 || lastDhtRead == 0) {
    float newH = dht.readHumidity();
    float newT = dht.readTemperature();
    if (!isnan(newH)) humidityRH = newH;
    if (!isnan(newT)) temperatureC = newT;
    lastDhtRead = millis();
  }
}

void publishSerialStatus() {
  String t = isnan(temperatureC) ? "null" : String(temperatureC, 1);
  String h = isnan(humidityRH) ? "null" : String(humidityRH, 1);
  Serial.print("{\"type\":\"status\",");
  Serial.print("\"soilRaw\":"); Serial.print(soilRaw); Serial.print(",");
  Serial.print("\"soilPercent\":"); Serial.print(soilPercent); Serial.print(",");
  Serial.print("\"temperature\":"); Serial.print(t); Serial.print(",");
  Serial.print("\"humidity\":"); Serial.print(h); Serial.print(",");
  Serial.print("\"pumpOn\":"); Serial.print(pumpOn ? "true" : "false"); Serial.print(",");
  Serial.print("\"mode\":\""); Serial.print(autoMode ? "AUTO" : "MANUAL"); Serial.print("\",");
  Serial.print("\"threshold\":"); Serial.print(moistureThreshold);
  Serial.println("}");
}

void handleSerialCommands() {
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\n' || c == '\r') {
      serialCommand.trim();
      if (serialCommand == "MODE:AUTO") autoMode = true;
      else if (serialCommand == "MODE:MANUAL") { autoMode = false; setPump(false); }
      else if (serialCommand == "PUMP:ON") { autoMode = false; setPump(true); }
      else if (serialCommand == "PUMP:OFF") setPump(false);
      else if (serialCommand.startsWith("THRESHOLD:")) {
        moistureThreshold = constrain(serialCommand.substring(10).toInt(), 5, 80);
      }
      serialCommand = "";
    } else if (serialCommand.length() < 48) {
      serialCommand += c;
    }
  }
}

const char DASHBOARD[] PROGMEM = R"rawliteral(
<!doctype html><html><head><meta name="viewport" content="width=device-width,initial-scale=1">
<title>AgroSynapse Dashboard</title><style>
:root{--cream:#F6F3EC;--green:#8FBF9F;--deep:#174C3A;--blue:#6F8F9B;--plum:#76516B;--ink:#20352d}
*{box-sizing:border-box}body{margin:0;background:var(--cream);font-family:Arial,sans-serif;color:var(--ink)}
header{background:var(--deep);color:white;padding:24px 5%;border-radius:0 0 24px 24px}
h1{margin:0;font-size:clamp(24px,4vw,36px)}header p{margin:8px 0 0;color:#d9eadf}
main{max-width:1050px;margin:24px auto;padding:0 16px}.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(210px,1fr));gap:14px}
.card{background:white;border:1px solid #e4e2d9;border-radius:18px;padding:18px;box-shadow:0 5px 18px #193b2410}
.k{font-size:13px;color:#60746a}.v{font-size:30px;font-weight:700;margin:8px 0}.unit{font-size:14px;color:#687b70}
.panel{margin-top:16px}.actions{display:flex;gap:10px;flex-wrap:wrap}
button{border:0;border-radius:12px;padding:13px 18px;font-weight:700;cursor:pointer;background:var(--deep);color:white}
button.alt{background:var(--blue)}button.stop{background:var(--plum)}
input{padding:12px;border:1px solid #ccd7ce;border-radius:10px;width:90px;font-size:16px}
.status{display:inline-block;padding:6px 10px;border-radius:30px;background:#e5f2e9;color:#174c3a;font-weight:700}
small{color:#718078}.bar{height:10px;background:#e9eee9;border-radius:9px;overflow:hidden}.fill{height:100%;background:var(--green);width:0}
footer{padding:22px;text-align:center;color:#718078;font-size:12px}
</style></head><body>
<header><h1>AgroSynapse</h1><p>Multi-Sensor Based Intelligent Irrigation System · Live ESP32 dashboard</p></header>
<main><div style="display:flex;justify-content:space-between;gap:10px;flex-wrap:wrap;align-items:center;margin-bottom:16px">
<div>Device status: <span class="status" id="connection">Connecting…</span></div><small id="ip">ESP32 local network</small></div>
<div class="grid">
<div class="card"><div class="k">SOIL MOISTURE</div><div class="v"><span id="soil">--</span><span class="unit"> %</span></div><div class="bar"><div class="fill" id="soilbar"></div></div><small id="soilraw">Raw: --</small></div>
<div class="card"><div class="k">TEMPERATURE</div><div class="v"><span id="temp">--</span><span class="unit"> °C</span></div><small>DHT11 sensor</small></div>
<div class="card"><div class="k">HUMIDITY</div><div class="v"><span id="humid">--</span><span class="unit"> %RH</span></div><small>DHT11 sensor</small></div>
<div class="card"><div class="k">WATER PUMP</div><div class="v" id="pump">--</div><small id="mode">Mode: --</small></div>
</div>
<div class="card panel"><h3>Irrigation controls</h3><div class="actions">
<button onclick="setMode('AUTO')">Enable automatic</button><button class="alt" onclick="setMode('MANUAL')">Manual mode</button>
<button class="alt" onclick="pump('on')">Pump ON (15 sec max)</button><button class="stop" onclick="pump('off')">Pump OFF</button>
</div><p>Automatic watering starts when soil moisture falls below the threshold. A 15-second pump safety cut-off and 30-second cooldown are built in.</p>
<label>Moisture threshold (%) <input id="threshold" type="number" min="5" max="80" value="30"></label>
<button class="alt" onclick="saveThreshold()">Save threshold</button><p><small id="message">Waiting for sensor data…</small></p></div>
<div class="card panel"><h3>Connection help</h3><p>Connect your laptop to the Wi-Fi network <b>AgroSynapse</b>, password <b>Agro12345</b>, then open <b>http://192.168.4.1</b>.</p><p>For your own Wi-Fi, set WIFI_SSID and WIFI_PASSWORD in the firmware before flashing.</p></div>
</main><footer>AgroSynapse · ESP32 local dashboard · Keep electronics dry</footer>
<script>
async function api(path){const r=await fetch(path);if(!r.ok)throw Error('HTTP '+r.status);return r.json()}
async function refresh(){try{const d=await api('/api/status');document.getElementById('connection').textContent='Connected';document.getElementById('soil').textContent=d.soilPercent;document.getElementById('soilraw').textContent='Raw: '+d.soilRaw;document.getElementById('soilbar').style.width=d.soilPercent+'%';document.getElementById('temp').textContent=d.temperature===null?'--':d.temperature;document.getElementById('humid').textContent=d.humidity===null?'--':d.humidity;document.getElementById('pump').textContent=d.pumpOn?'ON':'OFF';document.getElementById('mode').textContent='Mode: '+d.mode;document.getElementById('threshold').value=d.threshold;document.getElementById('ip').textContent='ESP32 AP: 192.168.4.1';}catch(e){document.getElementById('connection').textContent='Disconnected';}}
async function setMode(m){try{await api('/api/mode?value='+m);msg('Mode changed to '+m);}catch(e){msg('Could not change mode');}}
async function pump(s){try{await api('/api/pump?state='+s);msg('Pump command: '+s);}catch(e){msg('Pump command failed');}}
async function saveThreshold(){let n=Number(document.getElementById('threshold').value);if(n<5||n>80){msg('Choose a threshold from 5 to 80%.');return;}try{await api('/api/config?threshold='+n);msg('Threshold saved.');}catch(e){msg('Could not save threshold');}}
function msg(t){document.getElementById('message').textContent=t}
refresh();setInterval(refresh,2000);
</script></body></html>
)rawliteral";

void handleRoot() { server.send_P(200, "text/html", DASHBOARD); }
void handleStatus() { readSensors(); server.send(200, "application/json", jsonStatus()); }
void handleMode() {
  if (server.hasArg("value")) autoMode = (server.arg("value") == "AUTO");
  if (!autoMode) setPump(false);
  server.send(200, "application/json", jsonStatus());
}
void handlePump() {
  if (server.hasArg("state")) {
    if (server.arg("state") == "on") { autoMode = false; setPump(true); }
    else setPump(false);
  }
  server.send(200, "application/json", jsonStatus());
}
void handleConfig() {
  if (server.hasArg("threshold")) moistureThreshold = constrain(server.arg("threshold").toInt(), 5, 80);
  server.send(200, "application/json", jsonStatus());
}

void setup() {
  Serial.begin(115200);
  pinMode(RELAY_PIN, OUTPUT);
  // Start with relay OFF, accounting for active-low/active-high board.
  digitalWrite(RELAY_PIN, RELAY_ACTIVE_LOW ? HIGH : LOW);
  pumpOn = false;
  analogReadResolution(12);
  dht.begin();

  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(AP_SSID, AP_PASSWORD);
  if (strlen(WIFI_SSID) > 0) WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  server.on("/", HTTP_GET, handleRoot);
  server.on("/api/status", HTTP_GET, handleStatus);
  server.on("/api/mode", HTTP_GET, handleMode);
  server.on("/api/pump", HTTP_GET, handlePump);
  server.on("/api/config", HTTP_GET, handleConfig);
  server.begin();

}

void loop() {
  server.handleClient();
  handleSerialCommands();
  readSensors();

  if (pumpOn && millis() - pumpStartedAt >= MAX_PUMP_RUN_MS) setPump(false);

  if (autoMode && !pumpOn && soilPercent < moistureThreshold &&
      millis() - lastPumpStoppedAt >= PUMP_COOLDOWN_MS) {
    setPump(true);
  }

  if (millis() - lastSerialPublish >= 1000) {
    publishSerialStatus();
    lastSerialPublish = millis();
  }
  delay(10);
}
