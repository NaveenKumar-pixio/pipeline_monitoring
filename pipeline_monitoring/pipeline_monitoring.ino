#include <WiFi.h>
#include <WebServer.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include <LiquidCrystal_I2C.h>
#include "HX711.h"

// ================= WIFI =================
const char* ssid = "Pipeline";
const char* password = "12345678";

WebServer server(80);

// ================= LCD =================
LiquidCrystal_I2C lcd(0x27, 16, 2);

// ================= TEMPERATURE =================
#define ONE_WIRE_BUS 4
OneWire oneWire(ONE_WIRE_BUS);
DallasTemperature tempSensor(&oneWire);

// ================= FLOW =================
#define FLOW_PIN 27
volatile int flowPulse = 0;
float flowRate = 0;
unsigned long oldTime = 0;

// ================= VIBRATION =================
#define VIBRATION_PIN 34

// ================= PH =================
#define PH_PIN 35

// ================= PRESSURE =================
#define HX_DT 18
#define HX_SCK 19
HX711 scale;
float pressureValue = 0;

// ================= INTERRUPT =================
void IRAM_ATTR pulseCounter() {
  flowPulse++;
}

// ================= SETUP =================
void setup() {
  Serial.begin(115200);

  lcd.init();
  lcd.backlight();

  tempSensor.begin();

  pinMode(FLOW_PIN, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(FLOW_PIN), pulseCounter, FALLING);

  pinMode(VIBRATION_PIN, INPUT);

  scale.begin(HX_DT, HX_SCK);
  scale.set_scale(2280.f);   // Adjust after calibration
  scale.tare();

  WiFi.begin(ssid, password);

  lcd.setCursor(0,0);
  lcd.print("Connecting WiFi");

  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
  }

  lcd.clear();
  lcd.setCursor(0,0);
  lcd.print("IP Address:");
  lcd.setCursor(0,1);
  lcd.print(WiFi.localIP());

  Serial.println("Connected IP: ");
  Serial.println(WiFi.localIP());

  server.on("/", handleRoot);
  server.on("/data", handleData);
  server.begin();
}

// ================= LOOP =================
void loop() {
  server.handleClient();
  printAllSensorValues();  // Continuous serial print
}

// ================= SENSOR READING FUNCTION =================
void readSensors(float &temperature, float &flow,
                 float &pressure, String &vibrationStatus,
                 float &phValue) {

  // Temperature
  tempSensor.requestTemperatures();
  temperature = tempSensor.getTempCByIndex(0);
  if (temperature == DEVICE_DISCONNECTED_C) temperature = -99;

  // Flow
  if ((millis() - oldTime) > 1000) {
    detachInterrupt(digitalPinToInterrupt(FLOW_PIN));
    flowRate = flowPulse / 7.5;
    flowPulse = 0;
    oldTime = millis();
    attachInterrupt(digitalPinToInterrupt(FLOW_PIN), pulseCounter, FALLING);
  }
  flow = flowRate;

  // Pressure
  pressure = scale.get_units(5);

  // Vibration
  int vibState = digitalRead(VIBRATION_PIN);
  vibrationStatus = (vibState == HIGH) ? "ABNORMAL" : "NORMAL";

  // PH
  int phRaw = analogRead(PH_PIN);
  float voltage = phRaw * (3.3 / 4095.0);
  phValue = 3.5 * voltage;  // Calibrate properly
}

// ================= SERIAL PRINT =================
void printAllSensorValues() {

  static unsigned long lastPrint = 0;

  if (millis() - lastPrint > 2000) {
    float temp, flow, pressure, ph;
    String vibration;

    readSensors(temp, flow, pressure, vibration, ph);

    Serial.println("====== SENSOR READINGS ======");
    Serial.print("Temperature: "); Serial.print(temp); Serial.println(" C");
    Serial.print("Flow Rate: "); Serial.print(flow); Serial.println(" L/min");
    Serial.print("Pressure: "); Serial.println(pressure);
    Serial.print("Vibration: "); Serial.println(vibration);
    Serial.print("pH: "); Serial.println(ph);
    Serial.println("=============================\n");

    lastPrint = millis();
  }
}

void handleRoot() {

  String html = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Pipeline Monitoring</title>
<style>
body {
  font-family: Arial;
  background: #f4f6f9;
  text-align: center;
}
.card {
  display: inline-block;
  background: white;
  padding: 20px;
  margin: 15px;
  border-radius: 12px;
  box-shadow: 0 4px 10px rgba(0,0,0,0.1);
  width: 200px;
}
.value {
  font-size: 22px;
  font-weight: bold;
}
.normal { color: green; }
.abnormal { color: red; }

/* CSV Export Controls */
.export-bar {
  margin: 20px auto;
  display: flex;
  justify-content: center;
  align-items: center;
  gap: 12px;
  flex-wrap: wrap;
}
.export-bar button {
  padding: 10px 20px;
  border: none;
  border-radius: 8px;
  font-size: 14px;
  cursor: pointer;
  font-weight: bold;
}
#btnExport {
  background: #2196F3;
  color: white;
}
#btnExport:hover { background: #1976D2; }
#btnClear {
  background: #f44336;
  color: white;
}
#btnClear:hover { background: #c62828; }
#logCount {
  font-size: 13px;
  color: #555;
}
</style>

<script>
// ---- Data log array ----
var dataLog = [];

function getTimestamp() {
  var d = new Date();
  return d.toLocaleDateString() + " " + d.toLocaleTimeString();
}

function updateDashboard() {
  fetch('/data')
  .then(response => response.json())
  .then(data => {
    document.getElementById("temp").innerHTML     = data.temp      + " \u00B0C";
    document.getElementById("flow").innerHTML     = data.flow      + " L/min";
    document.getElementById("pressure").innerHTML = data.pressure;
    document.getElementById("ph").innerHTML       = data.ph;

    var vib = document.getElementById("vibration");
    vib.innerHTML  = data.vibration;
    vib.className  = (data.vibration === "ABNORMAL") ? "value abnormal" : "value normal";

    // Log the reading
    dataLog.push({
      timestamp:  getTimestamp(),
      temp:       data.temp,
      flow:       data.flow,
      pressure:   data.pressure,
      ph:         data.ph,
      vibration:  data.vibration
    });

    document.getElementById("logCount").textContent =
      "Logged readings: " + dataLog.length;
  });
}

function exportCSV() {
  if (dataLog.length === 0) {
    alert("No data logged yet. Wait a few seconds for readings.");
    return;
  }

  var header = "Timestamp,Temperature (C),Flow Rate (L/min),Pressure,pH,Vibration\n";
  var rows = dataLog.map(function(r) {
    return [r.timestamp, r.temp, r.flow, r.pressure, r.ph, r.vibration].join(",");
  }).join("\n");

  var blob = new Blob([header + rows], { type: "text/csv" });
  var url  = URL.createObjectURL(blob);
  var a    = document.createElement("a");

  var now  = new Date();
  var filename = "pipeline_" +
    now.getFullYear() + "-" +
    String(now.getMonth()+1).padStart(2,"0") + "-" +
    String(now.getDate()).padStart(2,"0") + "_" +
    String(now.getHours()).padStart(2,"0") + "-" +
    String(now.getMinutes()).padStart(2,"0") + ".csv";

  a.href     = url;
  a.download = filename;
  a.click();
  URL.revokeObjectURL(url);
}

function clearLog() {
  if (confirm("Clear all " + dataLog.length + " logged readings?")) {
    dataLog = [];
    document.getElementById("logCount").textContent = "Logged readings: 0";
  }
}

// Poll every 2 seconds
setInterval(updateDashboard, 2000);
window.onload = updateDashboard;
</script>
</head>
<body>
<h2>Pipeline Monitoring Dashboard</h2>

<div class="card">
  <h3>Temperature</h3>
  <div class="value" id="temp">--</div>
</div>
<div class="card">
  <h3>Flow Rate</h3>
  <div class="value" id="flow">--</div>
</div>
<div class="card">
  <h3>Pressure</h3>
  <div class="value" id="pressure">--</div>
</div>
<div class="card">
  <h3>pH Value</h3>
  <div class="value" id="ph">--</div>
</div>
<div class="card">
  <h3>Vibration</h3>
  <div class="value normal" id="vibration">NORMAL</div>
</div>

<!-- Export Bar -->
<div class="export-bar">
  <button id="btnExport" onclick="exportCSV()">⬇ Export CSV</button>
  <button id="btnClear"  onclick="clearLog()">✕ Clear Log</button>
  <span id="logCount">Logged readings: 0</span>
</div>

</body>
</html>
)rawliteral";

  server.send(200, "text/html", html);
}
// ================= JSON DATA =================
void handleData() {

  float temp, flow, pressure, ph;
  String vibration;

  readSensors(temp, flow, pressure, vibration, ph);

  String json = "{";
  json += "\"temp\":" + String(temp,2) + ",";
  json += "\"flow\":" + String(flow,2) + ",";
  json += "\"pressure\":" + String(pressure,2) + ",";
  json += "\"vibration\":\"" + vibration + "\",";
  json += "\"ph\":" + String(ph,2);
  json += "}";

  server.send(200, "application/json", json);
}
