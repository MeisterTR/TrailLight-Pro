#include <Arduino.h>
#include <WiFi.h>
#include <ESPAsyncWebServer.h>
#include <AsyncTCP.h>
#include <EEPROM.h>
#include "logo.h"
#include "SPIFFS.h"
#include <ESPmDNS.h>

// ======================= EEPROM-Konfiguration =======================
#define EEPROM_SIZE 512
#define SSID_ADDR 0
#define PASS_ADDR 32
#define TEST_DURATION_ADDR 96
#define MAGIC_ADDR 101
#define MAGIC_VALUE 0x42

#define DEVICE_HOSTNAME "TrailLightPro"

// ======================= Versionierung =======================
const char* FW_VERSION = "2025.10.00960";
const char* BUILD_DATE = __DATE__ " " __TIME__;

// ======================= Netzwerk-Konfiguration =======================
String saved_ssid = "";
String saved_password = "";
const char* ap_ssid = "TrailLightPro";
const char* ap_password = "12345678";

// ======================= Batterie-Konfiguration =======================
const int BATTERY_PIN = 34;       // ADC-Pin (GPIO34)
const float VOLTAGE_MIN = 1.15;   // 0% - Akku leer
const float VOLTAGE_MAX = 2.10;   // 100% - Akku voll
float batteryPercent = 0;
float batteryVoltage = 0;

// ======================= Webserver =======================
AsyncWebServer server(80);
bool isAPMode = false;

// ======================= Ausgänge =======================
struct OutputPin {
  uint8_t pin;
  const char* name;
  uint8_t activeState;
  float wattage;
};

OutputPin outputPins[] = {
  // Pin, Name, Active State, Leistung (W)
  {32, "Schlusslicht links", HIGH, 10.0},
  {33, "Schlusslicht rechts", HIGH, 10.0},
  {25, "Blinker links", HIGH, 21.0},
  {26, "Blinker rechts", HIGH, 21.0},
  {12, "Bremslicht", HIGH, 42.0},
  {27, "Nebelschlussleuchte", HIGH, 21.0},
  {14, "Rückfahrscheinwerfer", HIGH, 16.0}
};

const size_t pinCount = sizeof(outputPins) / sizeof(OutputPin);
unsigned int testDuration = 3;

// ======================= Statusdefinitionen =======================
enum SystemStatus {
  STATUS_BOOTING,
  STATUS_WIFI_CONNECTED,
  STATUS_AP_MODE,
  STATUS_LOW_BATTERY,   // (nicht mehr direkt genutzt für LED-Umschaltung)
  STATUS_ERROR
};

SystemStatus currentStatus = STATUS_BOOTING;

// ======================= LED: Einfarbige Status-LED auf Pin 2 =======================
#define STATUS_LED_PIN      2
#define LED_PWM_PERCENT     20        // 0..100
#define LED_ON_DUTY         ((255 * LED_PWM_PERCENT) / 100)

// Struktur für ein Blinkmuster (AN/AUS im Wechsel, Start ist AN)
struct BlinkPattern {
  const uint16_t* seq;   // Zeiten in ms
  uint8_t length;        // Anzahl Elemente
};

// Zeitkonstanten
#define KURZ 100
#define MITTEL 250
#define LANG 600

// Musterdefinitionen
const uint16_t patternBoot[]        = {LANG, 400};                  // langsam blinken
const uint16_t patternConnecting[]  = {MITTEL, MITTEL};             // mittelschnell
const uint16_t patternWifiOK[]      = {KURZ, 1900};                 // kurzer Ping alle ~2s
const uint16_t patternAPMode[]      = {KURZ, 200, KURZ, 1600};      // Doppelpuls
const uint16_t patternLowBattery[]  = {LANG, 200, KURZ, 1100};      // lang-kurz
const uint16_t patternCritBattery[] = {150, 150};                   // schnell
const uint16_t patternError[]       = {1000, 1000};                 // deutlich langsam
const uint16_t patternRestart[]     = {KURZ, 150, LANG, 150, KURZ, 500}; // einmalig: kurz-lang-kurz

// Pattern-Objekte
BlinkPattern PAT_BOOT        = {patternBoot,        2};
BlinkPattern PAT_CONNECTING  = {patternConnecting,  2};
BlinkPattern PAT_WIFI_OK     = {patternWifiOK,      2};
BlinkPattern PAT_AP_MODE     = {patternAPMode,      4};
BlinkPattern PAT_LOW_BATT    = {patternLowBattery,  4};
BlinkPattern PAT_CRIT_BATT   = {patternCritBattery, 2};
BlinkPattern PAT_ERROR       = {patternError,       2};
BlinkPattern PAT_RESTART     = {patternRestart,     6};

// Laufzeitvariablen LED
BlinkPattern* currentPattern = &PAT_BOOT;
uint8_t patternIndex = 0;
unsigned long lastToggle = 0;
bool ledState = false;

void setupStatusLed() {
  pinMode(STATUS_LED_PIN, OUTPUT);
  analogWrite(STATUS_LED_PIN, 0);   // LED aus
}

void selectPattern(BlinkPattern* p) {
  if (currentPattern == p) return;
  currentPattern = p;
  patternIndex = 0;
  ledState = true;
  analogWrite(STATUS_LED_PIN, LED_ON_DUTY); // Start mit AN
  lastToggle = millis();
}

void runLedPattern() {
  if (!currentPattern) return;
  unsigned long now = millis();
  if (now - lastToggle >= currentPattern->seq[patternIndex]) {
    ledState = !ledState;
    analogWrite(STATUS_LED_PIN, ledState ? LED_ON_DUTY : 0);
    lastToggle = now;
    patternIndex++;
    if (patternIndex >= currentPattern->length) patternIndex = 0;
  }
}

// zentrale Szenenlogik (Prioritäten)
void updateLedScene() {
  // Höchste Priorität zuerst
  if (currentStatus == STATUS_ERROR) {
    selectPattern(&PAT_ERROR);
  } else if (batteryPercent < 10) {
    selectPattern(&PAT_CRIT_BATT);
  } else if (batteryPercent < 20) {
    selectPattern(&PAT_LOW_BATT);
  } else if (WiFi.status() == WL_DISCONNECTED || WiFi.status() == WL_IDLE_STATUS) {
    selectPattern(&PAT_CONNECTING);
  } else if (isAPMode) {
    selectPattern(&PAT_AP_MODE);
  } else if (currentStatus == STATUS_WIFI_CONNECTED) {
    selectPattern(&PAT_WIFI_OK);
  } else {
    selectPattern(&PAT_BOOT);
  }
}

// optionaler, kurzer Blink vor Neustart (blocking, aber < 1 s)
void blinkRestartPattern() {
  for (uint8_t i = 0; i < PAT_RESTART.length; i++) {
    analogWrite(STATUS_LED_PIN, (i % 2 == 0) ? LED_ON_DUTY : 0);
    delay(PAT_RESTART.seq[i]);
  }
  analogWrite(STATUS_LED_PIN, 0);
}

// ======================= EEPROM-Funktionen =======================
void saveTestDuration(unsigned int duration) {
  EEPROM.begin(EEPROM_SIZE);
  EEPROM.write(TEST_DURATION_ADDR, duration);
  EEPROM.commit();
  EEPROM.end();
}

unsigned int loadTestDuration() {
  EEPROM.begin(EEPROM_SIZE);
  unsigned int duration = EEPROM.read(TEST_DURATION_ADDR);
  EEPROM.end();
  if (duration < 1 || duration > 10) duration = 3;
  return duration;
}

void saveWiFiCredentials(const String &ssid, const String &password) {
  EEPROM.begin(EEPROM_SIZE);
  for (int i = 0; i < 32; ++i) EEPROM.write(SSID_ADDR + i, i < ssid.length() ? ssid[i] : 0);
  for (int i = 0; i < 64; ++i) EEPROM.write(PASS_ADDR + i, i < password.length() ? password[i] : 0);
  EEPROM.commit();
  EEPROM.end();
}

void loadWiFiCredentials() {
  static bool loaded = false;
  if (loaded) return;

  EEPROM.begin(EEPROM_SIZE);

  saved_ssid = "";
  for (int i = 0; i < 32; ++i) {
    uint8_t b = EEPROM.read(SSID_ADDR + i);
    if (b == 0x00 || b == 0xFF) break;
    if (b >= 32 && b <= 126) saved_ssid += char(b);
  }

  saved_password = "";
  for (int i = 0; i < 64; ++i) {
    uint8_t b = EEPROM.read(PASS_ADDR + i);
    if (b == 0x00 || b == 0xFF) break;
    if (b >= 32 && b <= 126) saved_password += char(b);
  }

  EEPROM.end();
  loaded = true;
}

// ======================= Hilfsfunktionen =======================
void setupPins() {
  for (size_t i = 0; i < pinCount; i++) {
    pinMode(outputPins[i].pin, OUTPUT);
    digitalWrite(outputPins[i].pin, outputPins[i].activeState == HIGH ? LOW : HIGH);
  }
}

String getBatteryStatus() {
  int rawValue = analogRead(BATTERY_PIN);
  batteryVoltage = (rawValue * 3.3) / 4095.0;
  batteryPercent = 100.0 * (batteryVoltage - VOLTAGE_MIN) / (VOLTAGE_MAX - VOLTAGE_MIN);
  batteryPercent = constrain(batteryPercent, 0, 100);
  Serial.print("akku: ");
  Serial.println(batteryPercent);

  // Keine direkte LED-Umschaltung hier; das macht updateLedScene()
  return String(batteryPercent, 1) + "% (" + String(batteryVoltage, 2) + "V)";
}

// ======================= Netzwerk/Modi =======================
void setupAccessPoint() {
  WiFi.softAPdisconnect(true);
  delay(100);

  if (!WiFi.softAP(ap_ssid, ap_password)) {
    Serial.println("AP-Erstellung fehlgeschlagen! Neuer Versuch...");
    currentStatus = STATUS_ERROR;
    // bei sofortigem Restart ist LED-Feedback ohnehin kurz
    delay(1000);
    ESP.restart();
  }
  WiFi.softAPsetHostname(DEVICE_HOSTNAME);
  currentStatus = STATUS_AP_MODE;
  Serial.println("AP-Modus aktiv");
  Serial.print("AP Hostname: ");
  Serial.println(WiFi.softAPgetHostname());
  Serial.print("AP IP: ");
  Serial.println(WiFi.softAPIP());
  isAPMode = true;
}

void connectToWiFi() {
  loadWiFiCredentials();

  if (saved_ssid.length() == 0) {
    Serial.println("Keine WiFi-Daten gespeichert - Starte AP-Modus");
    setupAccessPoint();
    return;
  }

  WiFi.mode(WIFI_AP_STA);
  WiFi.setHostname(DEVICE_HOSTNAME);

  if (saved_ssid.length() > 0) {
    WiFi.begin(saved_ssid.c_str(), saved_password.c_str());
    for (int i = 0; i < 20; i++) {
      if (WiFi.status() == WL_CONNECTED) {
        isAPMode = false;
        currentStatus = STATUS_WIFI_CONNECTED;
        Serial.println("\nWiFi verbunden! AP als Fallback aktiv");
        return;
      }
      delay(500);
      Serial.print(".");
    }
  }

  Serial.println("\nKeine WiFi-Verbindung - Nur AP-Modus");
  setupAccessPoint();
}

// ======================= HTML / Web UI =======================
String generatePage() {
  unsigned long uptime = millis() / 1000;

  String lightNames;
  for (size_t i = 0; i < pinCount; i++) {
    if (i > 0) lightNames += ",";
    lightNames += outputPins[i].name;
  }

  String html = R"rawliteral(
<!DOCTYPE html>
<html lang="de">
<head>
  <meta charset="UTF-8">
  <meta name="viewport" content="width=device-width, initial-scale=1.0">
  <meta name="theme-color" content="#6200EE">
  <link rel="manifest" href="/manifest.json">
  <link rel="stylesheet" href="/style.css">
  <script src="/script.js"></script>
  <link rel="icon" href="/logo-192.png" type="image/png">
  <title>TrailLight Pro</title>
  <link href="https://fonts.googleapis.com/css2?family=Roboto&display=swap" rel="stylesheet">
</head>
<body>
<header>
  <img src="/logo-192.png" alt="Logo">
  <h1>TrailLight Pro</h1>
  <div class="header-right">
    <div class="battery-container" id="batteryContainer">
      <div class="battery-icon">
        <div class="battery-level" id="batteryLevel"></div>
      </div>
      <span class="battery-percent" id="batteryPercent">)rawliteral";

  html += String(static_cast<int>(batteryPercent)) + R"rawliteral(%</span>
    </div>
    <button class="settings-btn" onclick="openSettings()">⚙️</button>
  </div>
</header>
<div id="wifiModal" class="modal">
  <div class="modal-header">
    <h3 style="color: #6200EE;">Verfügbare WiFi-Netzwerke</h3>
    <button class="close-btn" onclick="document.getElementById('wifiModal').style.display='none'">&times;</button>
  </div>
  <div class="modal-content">
    <button class="mdc-button" onclick="scanWifiNetworks()" style="margin-bottom: 20px;">
      <span class="mdc-button__label">Netzwerke neu scannen</span>
    </button>
    <div id="wifiList" style="width: 100%; max-height: 300px; overflow-y: auto;"></div>
  </div>
</div>
<div id="settingsModal" class="modal">
  <div class="modal-header">
    <h3 style="color: #6200EE;">Einstellungen</h3>
    <button class="close-btn" onclick="closeModal()">&times;</button>
  </div>
  <div class="modal-content">
    <div style="display: flex; justify-content: center; gap: 16px; margin-bottom: 24px; flex-wrap: wrap;">
      <div class="mdc-chip" style="background-color: )rawliteral";
  html += (isAPMode ? "#FFF3E0" : "#E8F5E9");
  html += R"rawliteral(;"><div class="mdc-chip__icon mdc-chip__icon--leading" style="color: )rawliteral";
  html += (isAPMode ? "#FB8C00" : "#4CAF50");
  html += R"rawliteral(;"><i class="material-icons">)rawliteral";
  html += (isAPMode ? "wifi_tethering" : "wifi");
  html += R"rawliteral(</i></div><div class="mdc-chip__text">)rawliteral";
  html += (isAPMode ? "AP-Modus" : "WLAN: " + saved_ssid);
  html += R"rawliteral(</div></div>
      <div class="mdc-chip battery-chip" style="background-color: #E8F5E9;">
        <div class="mdc-chip__icon mdc-chip__icon--leading" style="color: #4CAF50;">
          <i class="material-icons">battery_full</i>
        </div>
        <div class="mdc-chip__text">
          ${String((batteryVoltage * 6), 2)}V
        </div>
      </div>
    </div>
    <div class="input-container">
      <div class="mdc-text-field">
        <label class="mdc-text-field__label">Testdauer (Sekunden)</label>
        <input type="number" id="testDuration" class="mdc-text-field__input" min="1" max="10" value=")rawliteral";
  html += String(testDuration);
  html += R"rawliteral(" style="text-align: center;">
      </div>
    </div>
    <button class="mdc-button" onclick="scanWifiNetworks()" style="margin-top: 10px;">
      <span class="mdc-button__label">WiFi-Netzwerke suchen</span>
    </button>
    <div class="input-container">
      <div class="mdc-text-field">
        <label class="mdc-text-field__label">WiFi SSID</label>
        <input type="text" id="wifiSsid" class="mdc-text-field__input" value=")rawliteral";
  html += saved_ssid;
  html += R"rawliteral(" style="text-align: center;">
      </div>
    </div>
    <div class="input-container">
      <div class="mdc-text-field">
        <label class="mdc-text-field__label">WiFi Passwort</label>
        <input type="password" id="wifiPassword" class="mdc-text-field__input" value=")rawliteral";
  html += saved_password;
  html += R"rawliteral(" style="text-align: center;">
      </div>
    </div>
    <button class="mdc-button" onclick="saveAllSettings()">
      <span class="mdc-button__label">Einstellungen speichern</span>
    </button>
  </div>
</div>
<div id="warningModal" class="modal">
  <div class="modal-header">
    <h3 style="color: #F44336;">Warnung!</h3>
    <button class="close-btn" onclick="closeWarningModal()">&times;</button>
  </div>
  <div class="modal-content">
    <p id="warningMessage" style="text-align: center; font-size: 18px; margin-bottom: 20px;">
      Die maximale Leistung von 60W wurde überschritten!
    </p>
    <p id="currentPower" style="text-align: center; font-size: 16px; color: #666;">
      Aktuelle Leistung: <span id="powerValue">0</span>W
    </p>
    <button class="mdc-button" style="background-color: #F44336;" onclick="closeWarningModal()">
      <span class="mdc-button__label">Verstanden</span>
    </button>
  </div>
</div>
<div class="container">
  <button class="button" id="testAllBtn" onclick="startTestMode()">Testmodus starten</button>
  <div class="progress-container" id="progressContainer" style="display:none;">
    <div class="progress-bar" id="progressBar"></div>
  </div>
)rawliteral";

  for (size_t i = 0; i < pinCount; i++) {
    html += "<button class=\"button\" id=\"btn" + String(i) + "\" onclick=\"togglePin(" + String(i) + ")\">";
    html += outputPins[i].name;
    html += "</button>\n";
  }

  html += R"rawliteral(
</div>
<footer>
  TLP v)rawliteral";
  html += FW_VERSION;
  html += R"rawliteral( | Uptime: )rawliteral";
  html += String(uptime/3600) + "h " + String((uptime%3600)/60) + "min";
  html += R"rawliteral( | © MeisterTR
</footer>
</body>
</html>
)rawliteral";

  return html;
}

// ======================= Webserver-Handler =======================
void handleToggle(AsyncWebServerRequest *request) {
  if (!request->hasParam("pin")) {
    request->send(400, "text/plain", "Missing pin parameter");
    return;
  }
  int id = request->getParam("pin")->value().toInt();
  if (id < 0 || id >= (int)pinCount) {
    request->send(400, "text/plain", "Invalid pin ID");
    return;
  }

  // Leistungsgrenze prüfen
  float totalPower = 0;
  for (size_t i = 0; i < pinCount; i++) {
    if (digitalRead(outputPins[i].pin) == outputPins[i].activeState) {
      totalPower += outputPins[i].wattage;
    }
  }
  if (digitalRead(outputPins[id].pin) != outputPins[id].activeState) {
    totalPower += outputPins[id].wattage;
  }

  if (totalPower > 60.0) {
    String jsonResponse = "{\"status\":\"error\",\"message\":\"Leistungsgrenze überschritten\",\"currentPower\":" + String(totalPower) + "}";
    request->send(200, "application/json", jsonResponse);
    return;
  }

  // Schalten
  uint8_t state = digitalRead(outputPins[id].pin);
  uint8_t newState = (state == outputPins[id].activeState) ? !outputPins[id].activeState : outputPins[id].activeState;
  digitalWrite(outputPins[id].pin, newState);

  request->send(200, "application/json",
                "{\"status\":\"success\",\"state\":" +
                String(digitalRead(outputPins[id].pin) == outputPins[id].activeState ? 1 : 0) + "}");
}

void handleBattery(AsyncWebServerRequest *request) {
  getBatteryStatus();
  String json = "{";
  json += "\"percent\":" + String(batteryPercent) + ",";
  json += "\"voltage\":" + String(batteryVoltage, 2) + ",";
  json += "\"mode\":\"" + String(isAPMode ? "ap" : "wifi") + "\"";
  json += "}";
  request->send(200, "application/json", json);
}

void handleStatus(AsyncWebServerRequest *request) {
  String json = "[";
  for (size_t i = 0; i < pinCount; i++) {
    if (i > 0) json += ",";
    json += String(digitalRead(outputPins[i].pin) == outputPins[i].activeState ? "1" : "0");
  }
  json += "]";
  request->send(200, "application/json", json);
}

void handleSettings(AsyncWebServerRequest *request) {
  if (!request->hasParam("duration", true) ||
      !request->hasParam("ssid", true) ||
      !request->hasParam("password", true)) {
    request->send(400, "text/plain", "Fehlende Parameter");
    return;
  }

  int newDuration = request->getParam("duration", true)->value().toInt();
  String newSSID = request->getParam("ssid", true)->value();
  String newPassword = request->getParam("password", true)->value();

  testDuration = newDuration;
  saveTestDuration(testDuration);

  bool wifiChanged = (newSSID != saved_ssid) || (newPassword != saved_password);
  saveWiFiCredentials(newSSID, newPassword);

  if (wifiChanged) {
    request->send(200, "application/json",
                  "{\"status\":\"success\",\"restart\":true,\"message\":\"Einstellungen gespeichert! Neustart wegen WiFi-Änderung...\"}");
    blinkRestartPattern();  // Optionaler kurzer Hinweis
    ESP.restart();
  } else {
    request->send(200, "application/json",
                  "{\"status\":\"success\",\"restart\":false,\"message\":\"Einstellungen gespeichert\"}");
  }
}

void handleScanWifi(AsyncWebServerRequest *request) {
  if (isAPMode) {
    WiFi.softAPdisconnect(true);
    WiFi.mode(WIFI_STA);
    WiFi.disconnect();
    delay(100);
  }

  int n = WiFi.scanNetworks();
  String json = "[";
  for (int i = 0; i < n; ++i) {
    if (i) json += ",";
    json += "{";
    json += "\"ssid\":\"" + WiFi.SSID(i) + "\",";
    json += "\"rssi\":" + String(WiFi.RSSI(i)) + ",";
    json += "\"encrypted\":" + String(WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? "false" : "true");
    json += "}";
  }
  json += "]";

  if (isAPMode) {
    WiFi.mode(WIFI_AP_STA);
    WiFi.softAP(ap_ssid, ap_password);
  }

  request->send(200, "application/json", json);
  WiFi.scanDelete();
}

void handleCSS(AsyncWebServerRequest *request) {
  if (SPIFFS.exists("/style.min.css")) {
    request->send(SPIFFS, "/style.min.css", "text/css");
  } else {
    request->send(404, "text/plain", "CSS not found");
  }
}

void handleScript(AsyncWebServerRequest *request) {
  if (SPIFFS.exists("/script.js")) {
    request->send(SPIFFS, "/script.js", "application/javascript");
  } else {
    request->send(404, "text/plain", "Script not found");
  }
}

void handleLogo192(AsyncWebServerRequest *request) {
  if (SPIFFS.exists("/logo-192.png")) {
    AsyncWebServerResponse *response = request->beginResponse(SPIFFS, "/logo-192.png", "image/png");
    response->addHeader("Cache-Control", "public, max-age=2592000, immutable");
    response->addHeader("Expires", "2592000");
    request->send(response);
  } else {
    request->send(404, "text/plain", "192px logo not found");
  }
}

void handleLogo512(AsyncWebServerRequest *request) {
  if (SPIFFS.exists("/logo-512.png")) {
    request->send(SPIFFS, "/logo-512.png", "image/png");
  } else {
    request->send(404, "text/plain", "512px logo not found");
  }
}

void handleManifest(AsyncWebServerRequest *request) {
  String manifest = R"({
    "name": "Lichttester",
    "short_name": "Lichter",
    "start_url": "/",
    "scope": "/",
    "display": "standalone",
    "orientation": "portrait",
    "theme_color": "#6200EE",
    "background_color": "#ECEFF1",
    "icons": [
      { "src": "logo-192.png", "sizes": "192x192", "type": "image/png", "purpose": "any" },
      { "src": "logo-512.png", "sizes": "512x512", "type": "image/png", "purpose": "any" }
    ]
  })";
  request->send(200, "application/manifest+json", manifest);
}

void handleServiceWorker(AsyncWebServerRequest *request) {
  String js = R"(
    const CACHE_NAME = 'lichttester-final-v2';
    const ASSETS = ['/', '/index.html', '/manifest.json', '/?source=pwa'];
    self.addEventListener('install', (e) => {
      e.waitUntil(caches.open(CACHE_NAME).then(cache => cache.addAll(ASSETS)).then(() => self.skipWaiting()));
    });
    self.addEventListener('fetch', (e) => {
      e.respondWith(caches.match(e.request).then(response => response || fetch(e.request)));
    });
  )";
  request->send(200, "application/javascript", js);
}

void handleRoot(AsyncWebServerRequest *request) {
  if (request->header("X-Forwarded-Proto") == "http") {
    String redirectUrl = "https://" + request->header("Host") + request->url();
    AsyncWebServerResponse *response = request->beginResponse(301);
    response->addHeader("Location", redirectUrl);
    request->send(response);
    return;
  }
  request->send(200, "text/html", generatePage());
}

// ======================= setup / loop =======================
void setup() {
  Serial.begin(115200);
  EEPROM.begin(EEPROM_SIZE);

  // LED initialisieren & Boot-Muster
  setupStatusLed();
  selectPattern(&PAT_BOOT);

  // Erstinitialisierung EEPROM
  uint8_t magic = EEPROM.read(MAGIC_ADDR);
  if (magic != MAGIC_VALUE) {
    for (int i = 0; i < 32; ++i) EEPROM.write(SSID_ADDR + i, 0);
    for (int i = 0; i < 64; ++i) EEPROM.write(PASS_ADDR + i, 0);
    EEPROM.write(TEST_DURATION_ADDR, 3);
    EEPROM.write(MAGIC_ADDR, MAGIC_VALUE);
    EEPROM.commit();
  }

  Serial.println(F("\n\n==================================="));
  Serial.print(F("TrailLight Pro Firmware v"));
  Serial.println(FW_VERSION);
  Serial.print(F("Build: "));
  Serial.println(BUILD_DATE);
  Serial.println(F("==================================="));

  testDuration = loadTestDuration();

  // ADC vorbereiten
  analogReadResolution(12);

  // SPIFFS
  if (!SPIFFS.begin(true)) {
    Serial.println("SPIFFS Mount Failed");
  }

  // WLAN
  WiFi.setAutoReconnect(true);
  WiFi.persistent(true);
  connectToWiFi();

  // Ausgänge
  setupPins();

  // mDNS
  if (!MDNS.begin(DEVICE_HOSTNAME)) {
    Serial.println("Error setting up MDNS responder!");
  } else {
    Serial.println("mDNS responder started");
    Serial.print("You can now access the device at http://");
    Serial.print(DEVICE_HOSTNAME);
    Serial.println(".local");
  }

  // Webserver
  server.on("/", HTTP_GET, handleRoot);
  server.on("/toggle", HTTP_GET, handleToggle);
  server.on("/status", HTTP_GET, handleStatus);
  server.on("/battery", HTTP_GET, handleBattery);
  server.on("/manifest.json", HTTP_GET, handleManifest);
  server.on("/sw.js", HTTP_GET, handleServiceWorker);
  server.on("/saveall", HTTP_POST, handleSettings);
  server.on("/scanwifi", HTTP_GET, handleScanWifi);
  server.on("/style.css", HTTP_GET, handleCSS);
  server.on("/script.js", HTTP_GET, handleScript);
  server.on("/logo-192.png", HTTP_GET, handleLogo192);
  server.on("/logo-512.png", HTTP_GET, handleLogo512);
  server.begin();

  // initiale LED-Szene wählen
  updateLedScene();
}

void loop() {
  // LED-Szene regelmäßig neu bestimmen
  updateLedScene();
  // Blinkmuster abspielen
  runLedPattern();

  // Akku alle 30 Sekunden aktualisieren
  static unsigned long lastBatteryCheck = 0;
  if (millis() - lastBatteryCheck > 30000) {
    getBatteryStatus();
    lastBatteryCheck = millis();
  }
}
