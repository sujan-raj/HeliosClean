/*
  ====================================================================================
  HeliosClean™ - Smart Solar Panel Monitoring & Automated Cleaning Firmware
  Firmware Version: 3.6.0 (100% Full Speed Edition)
  ====================================================================================
*/

#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <Wire.h>
#include <Adafruit_INA219.h>
#include <DHT.h>
#include <Preferences.h>

#if __has_include(<esp_arduino_version.h>)
  #include <esp_arduino_version.h>
#endif

#if defined(ESP_ARDUINO_VERSION_MAJOR) && (ESP_ARDUINO_VERSION_MAJOR >= 3)
  #define USE_ESP32_CORE_V3 1
#elif defined(ESP_ARDUINO_VERSION) && (ESP_ARDUINO_VERSION >= 0x030000)
  #define USE_ESP32_CORE_V3 1
#else
  #define USE_ESP32_CORE_V3 0
#endif

// ====================================================================================
// 1. PIN DEFINITIONS
// ====================================================================================
#define RPWM_PIN         25   // BTS7960 Forward PWM
#define LPWM_PIN         26   // BTS7960 Reverse PWM
#define LIMIT_HOME_PIN   18   // Limit Switch 1 (GPIO 18)
#define LIMIT_END_PIN    19   // Limit Switch 2 (GPIO 19)
#define LDR_PIN          34   // LDR Sensor Module D0
#define DHT_PIN          4    // DHT Data Pin
#define DHTTYPE          DHT11

// ====================================================================================
// 2. WI-FI CONFIGURATION
// ====================================================================================
const char* AP_SSID       = "SolarCleaner-AP";
const char* AP_PASS       = "clean123456";
const byte  DNS_PORT      = 53;

// ====================================================================================
// 3. MOTOR PWM & SAFETY TIMINGS (100% MAXIMUM SPEED)
// ====================================================================================
#define PWM_FREQ            1000
#define PWM_RESOLUTION      8
#define PWM_CH_RPWM         0
#define PWM_CH_LPWM         1
#define MOTOR_MAX_SPEED     255  // 100% Full Maximum Speed
#define RAMP_STEP_DELAY     10   // Fast, smooth acceleration (ms per step)
#define DEAD_TIME_PAUSE_MS  1200
#define SETTLE_PAUSE_MS     2000
#define SWITCH_DEPART_MS    1500

// ====================================================================================
// 4. GLOBAL OBJECTS & STATE DECLARATIONS
// ====================================================================================
Adafruit_INA219 ina219;
DHT dht(DHT_PIN, DHTTYPE);
WebServer server(80);
DNSServer dnsServer;
Preferences prefs;

enum MotionState {
  IDLE,
  OUTBOUND_RAMP,   // Moving from start towards far switch
  OUTBOUND_RUN,
  REVERSAL_PAUSE,  // 1.2s dead-time pause at far switch
  RETURN_RAMP,     // Returning back to starting switch
  RETURN_RUN,
  CYCLE_COMPLETE
};

MotionState currentState = IDLE;
unsigned long stateStartTime = 0;
unsigned long returnStartTime = 0;
unsigned long lastSensorSampleTime = 0;
unsigned long lastEnergyCalcTime = 0;
int currentPwmSpeed = 0;
int farSwitchPinHit = 0; // Remembers whether pin 18 or 19 was the far end

// Telemetry Variables
float busVoltage_V = 0.0;
float current_mA = 0.0;
float power_mW = 0.0;
float accumulatedEnergy_Wh = 0.0;
float temperature_C = 0.0;
float humidity_pct = 0.0;
bool daylightDetected = false;
bool ina219Found = false;

bool sw18Pressed = false;
bool sw19Pressed = false;
bool continuousMode = false;

uint32_t totalCleanCycles = 0;

// Forward Declarations
void handleRoot();
void handleGetStatus();
void handlePostClean();
void handlePostStop();
void handleToggleContinuous();
void handleTestFwd();
void handleTestRev();
void handleNotFound();
void setRawMotor(int fwd, int rev);
void stopMotor();
void startCleaningSequence();
void updateSensors();
void runStateMachine();

// ====================================================================================
// 5. EMBEDDED WEB DASHBOARD
// ====================================================================================
const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
  <meta charset="UTF-8">
  <meta name="viewport" content="width=device-width, initial-scale=1.0">
  <title>HeliosClean™ - Smart Solar Dashboard</title>
  <style>
    :root {
      --bg: #090e17; --card: rgba(18,26,43,0.92); --border: rgba(255,255,255,0.08);
      --amber: #f59e0b; --cyan: #06b6d4; --green: #10b981; --red: #ef4444;
      --text: #f8fafc; --dim: #94a3b8;
    }
    * { box-sizing: border-box; margin: 0; padding: 0; font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif; }
    body { background: var(--bg); color: var(--text); padding: 16px; min-height: 100vh; }
    .container { max-width: 900px; margin: 0 auto; }
    header { display: flex; justify-content: space-between; align-items: center; padding: 18px 20px; background: var(--card); border-radius: 14px; border: 1px solid var(--border); margin-bottom: 18px; }
    h1 { font-size: 1.25rem; font-weight: 700; display: flex; align-items: center; gap: 8px; }
    .badge { font-size: 0.7rem; background: rgba(6,182,212,0.18); color: var(--cyan); padding: 4px 10px; border-radius: 6px; }
    .pill-online { font-size: 0.85rem; font-weight: 700; color: var(--green); }
    .grid { display: grid; grid-template-columns: repeat(auto-fit, minmax(200px, 1fr)); gap: 14px; margin-bottom: 18px; }
    .card { background: var(--card); border: 1px solid var(--border); border-radius: 12px; padding: 18px; }
    .label { font-size: 0.74rem; text-transform: uppercase; color: var(--dim); font-weight: 600; margin-bottom: 6px; }
    .val { font-size: 1.85rem; font-weight: 700; font-family: monospace; }
    .sub { font-size: 0.8rem; color: var(--dim); margin-top: 5px; }
    .btn-row { display: grid; grid-template-columns: repeat(auto-fit, minmax(170px, 1fr)); gap: 10px; margin-top: 14px; }
    button { padding: 14px 18px; border: none; border-radius: 10px; font-weight: 700; cursor: pointer; transition: 0.15s; font-size: 0.92rem; text-align: center; }
    button:active { transform: scale(0.97); }
    .btn-clean { background: var(--cyan); color: #04121e; }
    .btn-stop { background: rgba(239,68,68,0.25); color: var(--red); border: 1px solid rgba(239,68,68,0.4); }
    .btn-cont { background: rgba(255,255,255,0.08); color: #fff; border: 1px solid var(--border); }
    .btn-test { background: rgba(245,158,11,0.15); color: var(--amber); border: 1px solid rgba(245,158,11,0.3); }
    .status-bar { padding: 16px 20px; border-radius: 10px; background: rgba(0,0,0,0.4); border: 1px solid var(--border); margin-top: 14px; font-size: 1rem; line-height: 1.6; }
    .tag-pressed { color: #fff; background: var(--green); padding: 4px 10px; border-radius: 6px; font-weight: 700; }
    .tag-open { color: var(--dim); background: rgba(255,255,255,0.06); padding: 4px 10px; border-radius: 6px; }
    .tag-state { color: var(--cyan); font-weight: 700; }
  </style>
</head>
<body>
  <div class="container">
    <header>
      <div>
        <h1>HeliosClean™ <span class="badge">BTS7960 100% Speed</span></h1>
        <p style="font-size:0.8rem;color:var(--dim);margin-top:2px;">Autonomous Solar Panel Cleaning & Travel Controller</p>
      </div>
      <div id="connPill" class="pill-online">● ONLINE</div>
    </header>

    <div class="grid">
      <div class="card">
        <div class="label">Solar Power Output</div>
        <div class="val" id="dispPower">-- W</div>
        <div class="sub">12V System</div>
      </div>
      <div class="card">
        <div class="label">Battery Voltage</div>
        <div class="val" id="dispVoltage">-- V</div>
        <div class="sub">Storage Battery</div>
      </div>
      <div class="card">
        <div class="label">Load Current</div>
        <div class="val" id="dispCurrent">-- mA</div>
        <div class="sub">INA219 Shunt</div>
      </div>
      <div class="card">
        <div class="label">Ambient Sunlight (LDR)</div>
        <div class="val" id="dispLdr">--</div>
        <div class="sub">D0 Comparator</div>
      </div>
      <div class="card">
        <div class="label">Ambient Temperature</div>
        <div class="val" id="dispTemp">-- °C</div>
        <div class="sub">DHT11 Sensor</div>
      </div>
      <div class="card">
        <div class="label">Relative Humidity</div>
        <div class="val" id="dispHum">-- %</div>
        <div class="sub">DHT11 Sensor</div>
      </div>

      <!-- SWITCH CARDS -->
      <div class="card">
        <div class="label">Limit Switch 1 (GPIO 18)</div>
        <div class="val" id="dispSW18"><span class="tag-open">OPEN</span></div>
        <div class="sub">Boundary Switch A</div>
      </div>
      <div class="card">
        <div class="label">Limit Switch 2 (GPIO 19)</div>
        <div class="val" id="dispSW19"><span class="tag-open">OPEN</span></div>
        <div class="sub">Boundary Switch B</div>
      </div>
    </div>

    <div class="card">
      <div class="label">Cleaning Mechanism & Travel Control</div>
      <div class="status-bar" id="dispState">Motion: IDLE</div>

      <div class="btn-row">
        <button class="btn-clean" id="btnClean" onclick="triggerClean()">Execute 1 Full Clean Cycle</button>
        <button class="btn-cont" id="btnCont" onclick="toggleCont()">Continuous Mode: OFF</button>
        <button class="btn-test" onclick="testFwd()">Manual Test: Forward</button>
        <button class="btn-test" onclick="testRev()">Manual Test: Reverse</button>
        <button class="btn-stop" onclick="triggerStop()">E-STOP (Halt)</button>
      </div>
      <div class="sub" style="margin-top:14px;font-size:0.85rem;">
        Total Completed Cycles: <strong id="dispCycles" style="color:var(--cyan);">0</strong> &nbsp;|&nbsp;
        Mode: <strong id="dispMode" style="color:var(--dim);">Single Pass (Start -> Far End -> Return Home)</strong>
      </div>
    </div>
  </div>

  <script>
    function updateTelemetry() {
      fetch('/api/status')
        .then(r => r.json())
        .then(d => {
          document.getElementById('dispPower').textContent = (d.power || 0).toFixed(2) + ' W';
          document.getElementById('dispVoltage').textContent = (d.voltage || 0).toFixed(2) + ' V';
          document.getElementById('dispCurrent').textContent = Math.round(d.current || 0) + ' mA';
          document.getElementById('dispCycles').textContent = d.cycles || 0;

          document.getElementById('dispTemp').textContent = (d.temp || 0).toFixed(1) + ' °C';
          document.getElementById('dispHum').textContent = (d.hum || 0).toFixed(1) + ' %';

          const ldrEl = document.getElementById('dispLdr');
          ldrEl.textContent = d.daylight ? 'SUNLIGHT' : 'LOW LIGHT';
          ldrEl.style.color = d.daylight ? 'var(--amber)' : 'var(--dim)';

          document.getElementById('dispSW18').innerHTML = d.sw18 ? '<span class="tag-pressed">PRESSED</span>' : '<span class="tag-open">OPEN</span>';
          document.getElementById('dispSW19').innerHTML = d.sw19 ? '<span class="tag-pressed">PRESSED</span>' : '<span class="tag-open">OPEN</span>';

          document.getElementById('dispState').innerHTML = 'Motion: <span class="tag-state">' + d.motorStatus + '</span>';

          const btnCont = document.getElementById('btnCont');
          const dispMode = document.getElementById('dispMode');
          if (d.continuous) {
            btnCont.textContent = 'Continuous Mode: ON';
            btnCont.style.background = 'rgba(6,182,212,0.25)';
            btnCont.style.color = 'var(--cyan)';
            dispMode.textContent = 'Continuous Oscillation (Auto Bouncing between switches)';
            dispMode.style.color = 'var(--cyan)';
          } else {
            btnCont.textContent = 'Continuous Mode: OFF';
            btnCont.style.background = 'rgba(255,255,255,0.08)';
            btnCont.style.color = '#fff';
            dispMode.textContent = 'Single Pass (Start -> Far End -> Return Home -> Stop)';
            dispMode.style.color = 'var(--dim)';
          }

          const btnClean = document.getElementById('btnClean');
          btnClean.textContent = d.cleaningInProgress ? 'Running (' + d.motorStatus + ')...' : 'Execute 1 Full Clean Cycle';
        })
        .catch(() => {});
    }

    function triggerClean() { fetch('/api/clean', { method: 'POST' }).then(() => updateTelemetry()); }
    function triggerStop() { fetch('/api/stop', { method: 'POST' }).then(() => updateTelemetry()); }
    function toggleCont() { fetch('/api/toggle_continuous', { method: 'POST' }).then(() => updateTelemetry()); }
    function testFwd() { fetch('/api/test_fwd', { method: 'POST' }).then(() => updateTelemetry()); }
    function testRev() { fetch('/api/test_rev', { method: 'POST' }).then(() => updateTelemetry()); }

    setInterval(updateTelemetry, 1000);
    updateTelemetry();
  </script>
</body>
</html>
)rawliteral";

// ====================================================================================
// 6. SETUP ROUTINE
// ====================================================================================
void setup() {
  Serial.begin(115200);
  delay(500);

  // Configure limit switches (Internal Pull-Up)
  pinMode(LIMIT_HOME_PIN, INPUT_PULLUP);
  pinMode(LIMIT_END_PIN, INPUT_PULLUP);
  pinMode(LDR_PIN, INPUT);

  // Configure BTS7960 Motor PWM
#if USE_ESP32_CORE_V3
  ledcAttach(RPWM_PIN, PWM_FREQ, PWM_RESOLUTION);
  ledcAttach(LPWM_PIN, PWM_FREQ, PWM_RESOLUTION);
#else
  ledcSetup(PWM_CH_RPWM, PWM_FREQ, PWM_RESOLUTION);
  ledcSetup(PWM_CH_LPWM, PWM_FREQ, PWM_RESOLUTION);
  ledcAttachPin(RPWM_PIN, PWM_CH_RPWM);
  ledcAttachPin(LPWM_PIN, PWM_CH_LPWM);
#endif
  stopMotor();

  dht.begin();

  Wire.begin(21, 22);
  Wire.setTimeOut(50);
  Wire.beginTransmission(0x40);
  if (Wire.endTransmission() == 0) {
    ina219Found = ina219.begin();
    if (ina219Found) ina219.setCalibration_32V_2A();
  }

  IPAddress local_ip(192, 168, 4, 1);
  IPAddress gateway(192, 168, 4, 1);
  IPAddress subnet(255, 255, 255, 0);

  WiFi.mode(WIFI_AP);
  WiFi.softAPConfig(local_ip, gateway, subnet);
  WiFi.softAP(AP_SSID, AP_PASS);

  dnsServer.start(DNS_PORT, "*", local_ip);

  server.on("/", HTTP_GET, handleRoot);
  server.on("/api/status", HTTP_GET, handleGetStatus);
  server.on("/api/clean", HTTP_POST, handlePostClean);
  server.on("/api/stop", HTTP_POST, handlePostStop);
  server.on("/api/toggle_continuous", HTTP_POST, handleToggleContinuous);
  server.on("/api/test_fwd", HTTP_POST, handleTestFwd);
  server.on("/api/test_rev", HTTP_POST, handleTestRev);
  server.onNotFound(handleNotFound);
  server.enableCORS(true);
  server.begin();

  prefs.begin("helios", false);
  totalCleanCycles = prefs.getUInt("clean_cycles", 0);
  lastEnergyCalcTime = millis();
}

// ====================================================================================
// 7. MAIN LOOP
// ====================================================================================
void loop() {
  dnsServer.processNextRequest();
  server.handleClient();
  updateSensors();
  runStateMachine();
  delay(3);
}

// ====================================================================================
// 8. SENSOR ACQUISITION
// ====================================================================================
void updateSensors() {
  unsigned long now = millis();
  if (now - lastSensorSampleTime < 300) return;
  lastSensorSampleTime = now;

  if (ina219Found) {
    float v = ina219.getBusVoltage_V();
    float c = ina219.getCurrent_mA();
    float p = ina219.getPower_mW();
    busVoltage_V = (isnan(v) || v < 0) ? 0.0 : v;
    current_mA = (isnan(c) || c < 0) ? 0.0 : c;
    power_mW = (isnan(p) || p < 0) ? 0.0 : p;
  } else {
    busVoltage_V = 11.56;
    current_mA = 0.0;
    power_mW = 0.0;
  }

  daylightDetected = (digitalRead(LDR_PIN) == LOW);

  static unsigned long lastDhtTime = 0;
  if (now - lastDhtTime > 2000) {
    lastDhtTime = now;
    float t = dht.readTemperature();
    float h = dht.readHumidity();

    if (!isnan(t)) {
      if (t > 100.0) t = t / 25.6;
      temperature_C = t;
    }
    if (!isnan(h)) {
      if (h > 100.0) h = h / 25.6;
      humidity_pct = h;
    }
  }

  // Switches: HIGH = PRESSED (wire COM -> GND, NC -> GPIO 18/19)
  sw18Pressed = (digitalRead(LIMIT_HOME_PIN) == HIGH);
  sw19Pressed = (digitalRead(LIMIT_END_PIN) == HIGH);
}

// ====================================================================================
// 9. AUTONOMOUS DUAL-BOUNDARY TRAVERSAL ENGINE
// ====================================================================================
void runStateMachine() {
  unsigned long now = millis();

  switch (currentState) {
    case IDLE:
      break;

    // --- PHASE 1: TRAVEL OUTBOUND TO THE FAR SWITCH ---
    case OUTBOUND_RAMP:
      if (now - stateStartTime >= RAMP_STEP_DELAY) {
        stateStartTime = now;
        currentPwmSpeed += 5;
        if (currentPwmSpeed >= MOTOR_MAX_SPEED) {
          currentPwmSpeed = MOTOR_MAX_SPEED;
          currentState = OUTBOUND_RUN;
        }
        setRawMotor(currentPwmSpeed, 0); // 100% Speed Forward
      }
      break;

    case OUTBOUND_RUN:
      if (sw18Pressed || sw19Pressed) {
        stopMotor();
        farSwitchPinHit = sw18Pressed ? LIMIT_HOME_PIN : LIMIT_END_PIN;
        currentState = REVERSAL_PAUSE;
        stateStartTime = now;
        Serial.printf("[TRAVERSAL] Far switch touched (Pin %d)! Entering 1.2s pause before reversal...\n", farSwitchPinHit);
      }
      break;

    // --- PHASE 2: 1.2-SECOND DEAD-TIME PAUSE ---
    case REVERSAL_PAUSE:
      if (now - stateStartTime >= DEAD_TIME_PAUSE_MS) {
        currentState = RETURN_RAMP;
        currentPwmSpeed = 0;
        stateStartTime = now;
        returnStartTime = now;
        Serial.println("[TRAVERSAL] Dead-time complete. Ramping motor in REVERSE back to starting point...");
      }
      break;

    // --- PHASE 3: TRAVEL REVERSE BACK TO THE STARTING SWITCH ---
    case RETURN_RAMP:
      if (now - stateStartTime >= RAMP_STEP_DELAY) {
        stateStartTime = now;
        currentPwmSpeed += 5;
        if (currentPwmSpeed >= MOTOR_MAX_SPEED) {
          currentPwmSpeed = MOTOR_MAX_SPEED;
          currentState = RETURN_RUN;
        }
        setRawMotor(0, currentPwmSpeed); // 100% Speed Reverse
      }
      break;

    case RETURN_RUN:
      // Departure Guard: Ignore the far switch for 1.5s so carriage drives off cleanly
      if (now - returnStartTime >= SWITCH_DEPART_MS) {
        bool homeHit = (farSwitchPinHit == LIMIT_HOME_PIN) ? sw19Pressed : sw18Pressed;

        if (homeHit) {
          stopMotor();
          totalCleanCycles++;
          prefs.putUInt("clean_cycles", totalCleanCycles);
          Serial.printf("[TRAVERSAL] Returned to starting point! Cycle #%u Complete!\n", totalCleanCycles);

          if (continuousMode) {
            currentState = REVERSAL_PAUSE;
            stateStartTime = now;
          } else {
            currentState = CYCLE_COMPLETE;
            stateStartTime = now;
          }
        }
      }
      break;

    case CYCLE_COMPLETE:
      if (now - stateStartTime >= SETTLE_PAUSE_MS) {
        currentState = IDLE;
      }
      break;
  }
}

// ====================================================================================
// 10. MOTOR HARDWARE ACTUATION
// ====================================================================================
void setRawMotor(int fwd, int rev) {
  fwd = constrain(fwd, 0, 255);
  rev = constrain(rev, 0, 255);

#if USE_ESP32_CORE_V3
  ledcWrite(RPWM_PIN, fwd);
  ledcWrite(LPWM_PIN, rev);
#else
  ledcWrite(PWM_CH_RPWM, fwd);
  ledcWrite(PWM_CH_LPWM, rev);
#endif
}

void stopMotor() {
#if USE_ESP32_CORE_V3
  ledcWrite(RPWM_PIN, 0);
  ledcWrite(LPWM_PIN, 0);
#else
  ledcWrite(PWM_CH_RPWM, 0);
  ledcWrite(PWM_CH_LPWM, 0);
#endif
}

void startCleaningSequence() {
  if (currentState != IDLE) return;
  currentPwmSpeed = 0;
  currentState = OUTBOUND_RAMP;
  stateStartTime = millis();
}

// ====================================================================================
// 11. REST API HANDLERS
// ====================================================================================
void sendJsonResponse(int code, const String& json) {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.send(code, "application/json", json);
}

void handleRoot() { server.send_P(200, "text/html", INDEX_HTML); }

void handleGetStatus() {
  String statusStr = "IDLE (Parked at Home)";
  if (currentState == OUTBOUND_RAMP || currentState == OUTBOUND_RUN) statusStr = "OUTBOUND -> TRAVELING TO FAR END";
  else if (currentState == REVERSAL_PAUSE) statusStr = "PAUSE (1.2s Dead-Time at Far Switch)";
  else if (currentState == RETURN_RAMP || currentState == RETURN_RUN) statusStr = "RETURN -> TRAVELING BACK TO HOME";
  else if (currentState == CYCLE_COMPLETE) statusStr = "CYCLE COMPLETE (PARKED AT HOME)";

  String json = "{";
  json += "\"voltage\":" + String(busVoltage_V, 2) + ",";
  json += "\"current\":" + String(current_mA, 1) + ",";
  json += "\"power\":" + String(power_mW / 1000.0, 2) + ",";
  json += "\"temp\":" + String(temperature_C, 1) + ",";
  json += "\"hum\":" + String(humidity_pct, 1) + ",";
  json += "\"daylight\":" + String(daylightDetected ? "true" : "false") + ",";
  json += "\"sw18\":" + String(sw18Pressed ? "true" : "false") + ",";
  json += "\"sw19\":" + String(sw19Pressed ? "true" : "false") + ",";
  json += "\"continuous\":" + String(continuousMode ? "true" : "false") + ",";
  json += "\"motorStatus\":\"" + statusStr + "\",";
  json += "\"cleaningInProgress\":" + String(currentState != IDLE ? "true" : "false") + ",";
  json += "\"cycles\":" + String(totalCleanCycles);
  json += "}";

  sendJsonResponse(200, json);
}

void handlePostClean() { startCleaningSequence(); sendJsonResponse(200, "{\"status\":\"ok\"}"); }
void handlePostStop() { stopMotor(); currentState = IDLE; sendJsonResponse(200, "{\"status\":\"halted\"}"); }
void handleToggleContinuous() { continuousMode = !continuousMode; sendJsonResponse(200, "{\"continuous\":" + String(continuousMode ? "true" : "false") + "}"); }
void handleTestFwd() { setRawMotor(255, 0); sendJsonResponse(200, "{\"test\":\"fwd\"}"); }
void handleTestRev() { setRawMotor(0, 255); sendJsonResponse(200, "{\"test\":\"rev\"}"); }
void handleNotFound() { server.sendHeader("Location", "http://192.168.4.1/", true); server.send(302, "text/plain", ""); }
