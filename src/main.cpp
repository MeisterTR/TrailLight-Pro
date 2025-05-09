#include <Arduino.h>
#include "SPIFFS.h"
#include <WiFi.h>
#include <WebServer.h>
#include <EEPROM.h>
#include "logo.h"
#include <ArduinoOTA.h>
#include <ESPmDNS.h>
#include <DNSServer.h>

// EEPROM-Konfiguration
#define EEPROM_SIZE 512
#define SSID_ADDR 0
#define PASS_ADDR 32
#define TEST_DURATION_ADDR 96  // Nach SSID (32) und Passwort (64)

#define DEVICE_HOSTNAME "TrailLightPro"
// Versionierung
const char* FW_VERSION = "2025.5.00802";
const char* BUILD_DATE = __DATE__ " " __TIME__;

// Netzwerk-Konfiguration
String saved_ssid = "";
String saved_password = "";
const char* ap_ssid = "TrailLightPro";
const char* ap_password = "12345678";

// Batterie-Konfiguration
const int BATTERY_PIN = 34;       // ADC-Pin (GPIO34)
const float VOLTAGE_MIN = 1.15;    // 0% - Akku leer
const float VOLTAGE_MAX = 2.10;    // 100% - Akku voll
float batteryPercent = 0;
float batteryVoltage = 0;

WebServer server(80);
bool isAPMode = false;

// Pin-Konfiguration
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
DNSServer dnsServer;

// Hilfsfunktionen

// EEPROM-Funktionen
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
  
  // Standardwert (3 Sekunden) falls nicht gespeichert
  if (duration < 1 || duration > 10) {
    duration = 3;
  }
  return duration;
}

void saveWiFiCredentials(const String &ssid, const String &password) {
  EEPROM.begin(EEPROM_SIZE);
  
  // SSID speichern
  for (int i = 0; i < 32; ++i) {
    if (i < ssid.length()) {
      EEPROM.write(SSID_ADDR + i, ssid[i]);
    } else {
      EEPROM.write(SSID_ADDR + i, 0);
    }
  }
  
  // Passwort speichern
  for (int i = 0; i < 64; ++i) {
    if (i < password.length()) {
      EEPROM.write(PASS_ADDR + i, password[i]);
    } else {
      EEPROM.write(PASS_ADDR + i, 0);
    }
  }
  
  EEPROM.commit();
  EEPROM.end();
}

void loadWiFiCredentials() {
  static bool loaded = false;
  if(loaded) return;

  EEPROM.begin(EEPROM_SIZE);
  // SSID lesen
  saved_ssid = "";
  for (int i = 0; i < 32; ++i) {
    char c = EEPROM.read(SSID_ADDR + i);
    if (c != 0) {
      saved_ssid += c;
    }
  }
  
  // Passwort lesen
  saved_password = "";
  for (int i = 0; i < 64; ++i) {
    char c = EEPROM.read(PASS_ADDR + i);
    if (c != 0) {
      saved_password += c;
    }
  }
  
  EEPROM.end();
  loaded = true;
}

String getBatteryStatus() {
  int rawValue = analogRead(BATTERY_PIN);
  batteryVoltage = (rawValue * 3.3) / 4095.0;
  batteryPercent = 100.0 * (batteryVoltage - VOLTAGE_MIN) / (VOLTAGE_MAX - VOLTAGE_MIN);
  batteryPercent = constrain(batteryPercent, 0, 100);
  
  return String(batteryPercent, 1) + "% (" + String(batteryVoltage, 2) + "V)";
}
void setupAccessPoint() {
  WiFi.softAPdisconnect(true); // Zuerst bestehende Verbindung trennen
  delay(100);
  
  if(!WiFi.softAP(ap_ssid, ap_password)) {
    Serial.println("AP-Erstellung fehlgeschlagen! Neuer Versuch...");
    delay(1000);
    ESP.restart(); // Hartes Reset als Fallback
  }
  
  Serial.println("AP-Modus aktiv");
  Serial.print("AP IP: ");
  Serial.println(WiFi.softAPIP());
  isAPMode = true;
  
  // DNS-Server für bessere Erreichbarkeit
  dnsServer.start(53, "*", WiFi.softAPIP());
}

void connectToWiFi() {
  loadWiFiCredentials();

    // Direkt AP starten wenn keine SSID gespeichert ist
  if(saved_ssid.length() == 0) {
    Serial.println("Keine WiFi-Daten gespeichert - Starte AP-Modus");
    //WiFi.mode(WIFI_AP);
    setupAccessPoint();
    return;
  }

  WiFi.mode(WIFI_AP_STA); // Immer beide Modi ermöglichen
  WiFi.setHostname(DEVICE_HOSTNAME);

  if(saved_ssid.length() > 0) {
    WiFi.begin(saved_ssid.c_str(), saved_password.c_str());
    
    for(int i = 0; i < 20; i++) {
      if(WiFi.status() == WL_CONNECTED) {
        isAPMode = false;
        Serial.println("\nWiFi verbunden! AP als Fallback aktiv");
        // AP trotzdem im Hintergrund halten
        //WiFi.softAP(ap_ssid, ap_password); 
        return;
      }
      delay(500);
      Serial.print(".");
    }
  }
  
  // Falls keine Verbindung möglich
  Serial.println("\nKeine WiFi-Verbindung - Nur AP-Modus");
  //WiFi.mode(WIFI_AP);
  setupAccessPoint();
}


void setupPins() {
  for(size_t i = 0; i < pinCount; i++) {
    pinMode(outputPins[i].pin, OUTPUT);
    digitalWrite(outputPins[i].pin, outputPins[i].activeState == HIGH ? LOW : HIGH);
  }
}

// HTML Generator
String generatePage() {
  unsigned long uptime = millis() / 1000; // Sekunden seit Start

    // Erstelle kommagetrennte Lichtnamen-Liste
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

  <link rel="icon" href="data:image/png;base64,)rawliteral";

  html += logo_192_base64; // Verwende das 192x192 Icon als Favicon
  html += R"rawliteral(" type="image/png">
  <title>TrailLight Pro</title>
  <link href="https://fonts.googleapis.com/css2?family=Roboto&display=swap" rel="stylesheet">
  <style>
    body {
      font-family: 'Roboto', sans-serif;
      background: #ECEFF1;
      margin: 0;
      display: flex;
      flex-direction: column;
      min-height: 100vh;
    }
    header {
      background-color: #DDDDDD;
      padding: 10px;
      display: flex;
      align-items: center;
      color: black;
    }
    header img {
      height: 50px;
      margin-right: 10px;
    }
    header h1 {
      font-size: 24px;
      margin: 0;
    }
    footer {
      background: #6200EE;
      color: white;
      text-align: center;
      padding: 10px;
      font-size: 14px;
      margin-top: auto;
      box-shadow: 0 -2px 8px rgba(0,0,0,0.2);
    }
    .container {
      background: #CFD8DC;
      flex: 1;
      padding: 20px;
      display: flex;
      flex-direction: column;
      align-items: center;
    }
    .button {
      background: #3700B3;
      color: white;
      border: none;
      border-radius: 12px;
      padding: 20px;
      margin: 10px;
      font-size: 20px;
      width: 90%;
      max-width: 400px;
      cursor: pointer;
      transition: background 0.3s, transform 0.2s, box-shadow 0.3s;
      box-shadow: 0 4px 12px rgba(0,0,0,0.3);
    }
    .button.off {
      background: #FFFFFF;
      color: #333;
    }
    .button:active {
      transform: scale(0.97);
    }
    .settings-btn {
      background: transparent;
      border: none;
      font-size: 24px;
      margin-left: auto;
      cursor: pointer;
    }
  .modal {
    display: none;
    position: fixed;
    top: 50%;
    left: 50%;
    transform: translate(-50%, -50%);
    width: 85%; /* 80-90% Breite */
    max-width: 800px;
    background: white;
    padding: 20px;
    border-radius: 8px;
    box-shadow: 0 0 20px rgba(0,0,0,0.3);
    z-index: 1000;
  }
  
  .modal-header {
    display: flex;
    justify-content: space-between;
    align-items: center;
    border-bottom: 1px solid #ddd;
    padding-bottom: 10px;
    margin-bottom: 15px;
  }
  
  .close-btn {
    background: none;
    border: none;
    font-size: 24px;
    cursor: pointer;
    color: #666;
  }
  
    /* Zentrierter Container */
  .modal-content {
    display: flex;
    flex-direction: column;
    align-items: center;
    padding: 20px;
  }
  
  /* Material Input mit Zentrierung */
  .input-container {
    width: 90%;
    max-width: 300px;
    margin: 25px 0;
  }
  
  .mdc-text-field {
    width: 100%;
    position: relative;
  }
  
  .mdc-text-field__input {
    width: 100%;
    padding: 12px 0;
    border: none;
    border-bottom: 2px solid #6200EE;
    background-color: transparent;
    font-size: 16px;
    text-align: center; /* Text zentrieren */
  }
  
  .mdc-text-field__label {
    white-space: nowrap; /* Verhindert Zeilenumbruch */
    transform: translateX(-50%) translateY(0); /* Präzise Zentrierung */
    left: 50%;
    top: -20px;
    color: #6200EE;
    font-size: 14px;
    background: white;
    padding: 0 10px; /* Mehr Platz für den Text */
  }
  
  /* Material Button */
  .mdc-button {
    background-color: #6200EE;
    color: white;
    border: none;
    padding: 10px 20px;
    border-radius: 4px;
    font-size: 16px;
    cursor: pointer;
    transition: background 0.3s;
  }
  
  .mdc-button:hover {
    background-color: #3700B3;
  }
  /* Progress Bar Styling */
  .progress-container {
    width: 90%;
    max-width: 400px;
    height: 24px;
    background: #f0f0f0;
    border-radius: 12px;
    margin: 20px auto;
    overflow: hidden;
    display: none;
    box-shadow: inset 0 1px 3px rgba(0,0,0,0.2);
  }
  
  .progress-bar {
    height: 100%;
    background: linear-gradient(to right, #4CAF50, #8BC34A);
    width: 100%;
    transition: width 0.5s linear;
    border-radius: 12px;
  }

  /* Aktiver Button Stil */
  .button.active {
    position: relative;
    animation: pulse 1.5s infinite;
    border: 2px solid #4CAF50;
  }
  .button.active::after {
    content: "✓";
    position: absolute;
    right: 15px;
    top: 50%;
    transform: translateY(-50%);
    font-size: 24px;
  }

  @keyframes pulse {
    0% { transform: scale(1); }
    50% { transform: scale(1.03); }
    100% { transform: scale(1); }
  }
  .header-right {
    display: flex;
    align-items: center;
    margin-left: auto;
  }
  
  .battery-container {
    display: flex;
    align-items: center;
    margin-right: 15px;
    font-size: 14px;
  }
  
  .battery-icon {
    width: 24px;
    height: 12px;
    border: 1px solid #333;
    border-radius: 2px;
    position: relative;
    margin-right: 5px;
  }
  
  .battery-icon::before {
    content: "";
    position: absolute;
    right: -3px;
    top: 3px;
    width: 2px;
    height: 6px;
    background: #333;
    border-radius: 0 1px 1px 0;
  }
  
  .battery-level {
    position: absolute;
    top: 1px;
    left: 1px;
    bottom: 1px;
    background: #4CAF50;
    border-radius: 1px;
  }
  
  .battery-percent {
    color: #333;
  }
  
  /* Anpassung für niedrigen Akku */
  .battery-low .battery-level {
    background: #F44336;
  }
  /* Material Chip Styles */
  .mdc-chip {
    display: inline-flex;
    align-items: center;
    padding: 0 12px;
    border-radius: 16px;
    height: 32px;
    font-size: 14px;
    font-weight: 500;
    box-shadow: 0 2px 4px rgba(0,0,0,0.1);
    transition: all 0.3s cubic-bezier(0.4, 0, 0.2, 1);
  }
  
  .mdc-chip__icon {
    margin-right: 8px;
    margin-left: -4px;
    font-size: 18px;
  }
  
  .mdc-chip__text {
    white-space: nowrap;
    overflow: hidden;
    text-overflow: ellipsis;
    max-width: 120px;
  }
  #wifiModal {
    z-index: 1001; /* Muss höher sein als der z-index der Einstellungen (1000) */
  }

  /* Responsive Anpassungen */
  @media (max-width: 480px) {
    .mdc-chip {
      height: 40px;
      padding: 0 16px;
    }
    .mdc-chip__text {
      max-width: 80px;
    }
  .ripple {
    position: absolute;
    background: rgba(255, 255, 255, 0.4);
    border-radius: 50%;
    transform: scale(0);
    animation: ripple 0.6s linear;
  }
  @keyframes ripple {
    to { transform: scale(4); opacity: 0; }
  }
  </style>
</head>
<body>
<header>
  <img src="%LOGO_SRC%" alt="Logo">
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
    <!-- Material Design Status-Chips -->
    <div style="display: flex; justify-content: center; gap: 16px; margin-bottom: 24px; flex-wrap: wrap;">
      <!-- Netzwerk Status Chip -->
      <div class="mdc-chip" style="background-color: )rawliteral";
html += (isAPMode ? "#FFF3E0" : "#E8F5E9"); // Hintergrundfarbe basierend auf Modus
html += R"rawliteral(;">
        <div class="mdc-chip__icon mdc-chip__icon--leading" style="color: )rawliteral";
html += (isAPMode ? "#FB8C00" : "#4CAF50"); // Iconfarbe basierend auf Modus
html += R"rawliteral(;">
          <i class="material-icons">)rawliteral";
html += (isAPMode ? "wifi_tethering" : "wifi");
html += R"rawliteral(</i>
        </div>
        <div class="mdc-chip__text">
          )rawliteral";
html += (isAPMode ? "AP-Modus" : "WLAN: " + saved_ssid);
html += R"rawliteral(
        </div>
      </div>

      <!-- Batterie Status Chip -->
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
        <input type="number" id="testDuration" class="mdc-text-field__input"
               min="1" max="10" value=")rawliteral";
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
        <input type="text" id="wifiSsid" class="mdc-text-field__input"
               value=")rawliteral";
  html += saved_ssid;
  html += R"rawliteral(" style="text-align: center;">
      </div>
    </div>
    
    <div class="input-container">
      <div class="mdc-text-field">
        <label class="mdc-text-field__label">WiFi Passwort</label>
        <input type="password" id="wifiPassword" class="mdc-text-field__input"
               value=")rawliteral";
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

  // Buttons einfügen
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

<script>

document.querySelector('.mdc-text-field__input').addEventListener('focus', function() {
  this.parentNode.querySelector('.mdc-text-field__label').style.color = '#3700B3';
  this.parentNode.querySelector('.mdc-text-field__input').style.borderBottomColor = '#3700B3';
});

document.querySelector('.mdc-text-field__input').addEventListener('blur', function() {
  this.parentNode.querySelector('.mdc-text-field__label').style.color = '#6200EE';
  this.parentNode.querySelector('.mdc-text-field__input').style.borderBottomColor = '#6200EE';
});
// Ripple-Effekt für Buttons (Material Design)
document.querySelectorAll('.mdc-button').forEach(button => {
  button.addEventListener('click', function(e) {
    const ripple = document.createElement('span');
    ripple.classList.add('ripple');
    this.appendChild(ripple);
    
    const x = e.clientX - e.target.getBoundingClientRect().left;
    const y = e.clientY - e.target.getBoundingClientRect().top;
    
    ripple.style.left = `${x}px`;
    ripple.style.top = `${y}px`;
    
    setTimeout(() => ripple.remove(), 500);
  });
});

function showPowerWarning(currentPower) {
  document.getElementById("powerValue").textContent = currentPower;
  document.getElementById("warningModal").style.display = "block";
}

function closeWarningModal() {
  document.getElementById("warningModal").style.display = "none";
}

function togglePin(id) {
  fetch("/toggle?pin=" + id)
    .then(response => response.json())
    .then(data => {
      if(data.status === "error") {
        showPowerWarning(data.currentPower);
      } else {
        const btn = document.getElementById("btn" + id);
        if (data.state == 1) {
          btn.classList.remove('off');
        } else {
          btn.classList.add('off');
        }
      }
    });
}

function openWiFiSettings() {
  document.getElementById("wifiModal").style.display = "block";
}

function saveWiFiSettings() {
  const ssid = document.getElementById("wifiSsid").value;
  const password = document.getElementById("wifiPassword").value;
  
  fetch("/savewifi", {
    method: "POST",
    headers: {
      "Content-Type": "application/x-www-form-urlencoded",
    },
    body: "ssid=" + encodeURIComponent(ssid) + "&password=" + encodeURIComponent(password)
  })
  .then(response => {
    if (response.ok) {
      alert("WiFi-Daten gespeichert. Gerät startet neu...");
    } else {
      alert("Fehler beim Speichern!");
    }
  });
}
function loadStatus() {
  fetch("/status")
    .then(response => response.json())
    .then(states => {
      for (let i = 0; i < states.length; i++) {
        const btn = document.getElementById("btn" + i);
        if (states[i] == 1) {
          btn.classList.remove('off');
        } else {
          btn.classList.add('off');
        }
      }
    });
}
//Baterieanzeige
function updateStatus() {
  fetch("/battery")
    .then(response => response.json())
    .then(data => {
      const percent = data.percent;
      const voltage = data.voltage;
      
      const batteryContainer = document.getElementById("batteryContainer");
      const batteryLevel = document.getElementById("batteryLevel");
      const batteryPercent = document.getElementById("batteryPercent");
      
      // Akkustand anzeigen
      batteryLevel.style.width = `${percent}%`;
      batteryPercent.textContent = `${Math.round(percent)}%`;
      
      // Farbe basierend auf Akkustand ändern
      if (percent < 20) {
        batteryContainer.classList.add('battery-low');
      } else {
        batteryContainer.classList.remove('battery-low');
      }
      // Update Batterie-Chip im Einstellungsmodal
      updateBatteryChip(percent, voltage);
    });
}
function updateBatteryChip(percent, voltage) {
  const batteryChip = document.querySelector(".mdc-chip.battery-chip");
  if (!batteryChip) return;
  
  // Hintergrundfarbe basierend auf Spannung
  let bgColor, iconColor, icon;
  if (voltage < 1.5) {
    bgColor = "#FFEBEE";
    iconColor = "#F44336";
    icon = "battery_alert";
  } else if (voltage < 1.8) {
    bgColor = "#FFF3E0";
    iconColor = "#FB8C00";
    icon = "battery_std";
  } else {
    bgColor = "#E8F5E9";
    iconColor = "#4CAF50";
    icon = "battery_full";
  }
  
  // Chip aktualisieren
  batteryChip.style.backgroundColor = bgColor;
  batteryChip.querySelector(".mdc-chip__icon").style.color = iconColor;
  batteryChip.querySelector(".mdc-chip__icon i").textContent = icon;
  batteryChip.querySelector(".mdc-chip__text").textContent = `${(voltage * 6).toFixed(2)}V`;
}

// Für dei Einstellungen
function openSettings() {
  document.getElementById("settingsModal").style.display = "block";
}

function closeModal() {
  document.getElementById("settingsModal").style.display = "none";
}
function saveAllSettings() {
  const duration = document.getElementById("testDuration").value;
  const ssid = document.getElementById("wifiSsid").value;
  const password = document.getElementById("wifiPassword").value;
  
  fetch("/saveall", {
    method: "POST",
    headers: {
      "Content-Type": "application/x-www-form-urlencoded",
    },
    body: "duration=" + duration + "&ssid=" + encodeURIComponent(ssid) + 
          "&password=" + encodeURIComponent(password)
  })
  .then(response => response.json())
  .then(data => {
    if (data.status === "success") {
      if (data.restart) {
        // Orange gefärbte Neustart-Benachrichtigung
        const restartNotice = document.createElement('div');
        restartNotice.style.position = 'fixed';
        restartNotice.style.bottom = '20px';
        restartNotice.style.left = '50%';
        restartNotice.style.transform = 'translateX(-50%)';
        restartNotice.style.backgroundColor = '#FF9800'; // Orange statt Grün
        restartNotice.style.color = 'black'; // Schwarzer Text für bessere Lesbarkeit
        restartNotice.style.padding = '15px 25px';
        restartNotice.style.borderRadius = '8px';
        restartNotice.style.boxShadow = '0 4px 12px rgba(0,0,0,0.3)';
        restartNotice.style.zIndex = '1000';
        restartNotice.style.fontWeight = 'bold';
        restartNotice.style.textAlign = 'center';
        restartNotice.style.width = '80%';
        restartNotice.style.maxWidth = '400px';
        restartNotice.innerHTML = `
          <div style="font-size: 18px; margin-bottom: 5px;">${data.message}</div>
          <div style="font-size: 14px;">Das System startet jetzt neu...</div>
        `;
        
        document.body.appendChild(restartNotice);
        closeModal();
        setTimeout(() => {
          restartNotice.style.opacity = '0';
          setTimeout(() => restartNotice.remove(), 500);
        }, 3000);
      } else {
        // Kein Neustart nötig - einfach Bestätigung anzeigen
        const confirmation = document.createElement('div');
        confirmation.style.position = 'fixed';
        confirmation.style.bottom = '20px';
        confirmation.style.left = '50%';
        confirmation.style.transform = 'translateX(-50%)';
        confirmation.style.backgroundColor = '#4CAF50';
        confirmation.style.color = 'white';
        confirmation.style.padding = '10px 20px';
        confirmation.style.borderRadius = '4px';
        confirmation.style.boxShadow = '0 2px 10px rgba(0,0,0,0.2)';
        confirmation.style.zIndex = '1000';
        confirmation.textContent = data.message;
        
        document.body.appendChild(confirmation);
        closeModal();
        setTimeout(() => {
          confirmation.style.opacity = '0';
          setTimeout(() => confirmation.remove(), 500);
        }, 3000);
      }
    } else {
      alert("Fehler beim Speichern: " + (data.message || "Unbekannter Fehler"));
    }
  })
  .catch(error => {
    alert("Fehler beim Speichern: " + error);
  });
}

// Klick außerhalb des Modals zum Schließen
window.onclick = function(event) {
  const modal = document.getElementById("settingsModal");
  if (event.target == modal) {
    closeModal();
  }
}

// Für den Testteil
function startTestMode() {
  const btn = document.getElementById("testAllBtn");
  btn.disabled = true;
  const progressContainer = document.getElementById("progressContainer");
  const progressBar = document.getElementById("progressBar");
  progressContainer.style.display = "block";
  progressBar.style.width = "100%";
  
  const duration = parseInt(document.getElementById("testDuration").value);
  const totalTestTime = duration * )rawliteral" + String(pinCount) + R"rawliteral(;
  let remainingTime = totalTestTime;
  let currentIndex = 0;
  let currentTestPin = null;

  // Reset previous active states
  document.querySelectorAll('.button.active').forEach(btn => {
    btn.classList.remove('active');
  });

  const updateProgress = () => {
    const progress = (remainingTime / totalTestTime) * 100;
    progressBar.style.width = progress + "%";
    
    if(progress < 20) {
      progressBar.style.background = "linear-gradient(to right, #FF5722, #FF9800)";
    }
  };

  const activateNextLight = () => {
    // Previous light ausschalten
    if (currentTestPin !== null) {
      fetch("/toggle?pin=" + currentTestPin + "&state=0");
      document.getElementById("btn"+currentTestPin).classList.remove('active');
    }

    // Test beenden wenn alle Lichter durch
    if (currentIndex >= )rawliteral" + String(pinCount) + R"rawliteral() {
      clearInterval(testInterval);
      btn.disabled = false;
      progressContainer.style.display = "none";
      return;
    }

    // Nächstes Licht aktivieren
    currentTestPin = currentIndex; // )rawliteral" + String(pinCount) + R"rawliteral( - currentIndex - 1;  Umgekehrte Reihenfolge
    fetch("/toggle?pin=" + currentTestPin + "&state=1")
      .then(() => {
        document.getElementById("btn"+currentTestPin).classList.add('active');
      });
    
    currentIndex++;
  };

  // Sofort erstes Licht aktivieren
  activateNextLight();

  const testInterval = setInterval(() => {
    remainingTime--;
    updateProgress();
    
    if (remainingTime % duration === 0) {
      activateNextLight();
    }

    if (remainingTime <= 0) {
      clearInterval(testInterval);
    }
  }, 1000);
}
function scanWifiNetworks() {
  fetch('/scanwifi')
    .then(response => response.json())
    .then(networks => {
      const wifiList = document.getElementById('wifiList');
      wifiList.innerHTML = '';
      
      networks.forEach(network => {
        const item = document.createElement('div');
        item.style.padding = '10px';
        item.style.borderBottom = '1px solid #eee';
        item.style.display = 'flex';
        item.style.justifyContent = 'space-between';
        item.style.alignItems = 'center';
        
        const ssid = document.createElement('span');
        ssid.textContent = network.ssid;
        
        const strength = document.createElement('span');
        strength.style.color = network.rssi > -70 ? '#4CAF50' : network.rssi > -85 ? '#FFC107' : '#F44336';
        strength.textContent = '📶 ' + Math.min(100, 2 * (network.rssi + 100)) + '%';
        
        const lock = document.createElement('span');
        lock.textContent = network.encrypted ? '🔒' : '🔓';
        
        const selectBtn = document.createElement('button');
        selectBtn.textContent = 'Auswählen';
        selectBtn.style.padding = '5px 10px';
        selectBtn.style.borderRadius = '4px';
        selectBtn.style.border = 'none';
        selectBtn.style.backgroundColor = '#6200EE';
        selectBtn.style.color = 'white';
        selectBtn.onclick = () => {
          document.getElementById('wifiSsid').value = network.ssid;
          if (!network.encrypted) {
            document.getElementById('wifiPassword').value = '';
          }
          document.getElementById('wifiModal').style.display = 'none';
        };
        
        item.appendChild(ssid);
        item.appendChild(lock);
        item.appendChild(strength);
        item.appendChild(selectBtn);
        
        wifiList.appendChild(item);
      });
      
      document.getElementById('wifiModal').style.display = 'block';
    });
}
// Service Worker Registrierung
if('serviceWorker' in navigator) {
  window.addEventListener('load', () => {
    navigator.serviceWorker.register('/sw.js')
      .then(reg => console.log('Service Worker registriert:', reg))
      .catch(err => console.log('Service Worker Registrierung fehlgeschlagen:', err));
  });
}

// Alle 30 Sekunden aktualisieren
setInterval(updateStatus, 30000);
// Sofort beim Laden ausführen
updateStatus();

loadStatus();
</script>
</body>
</html>
)rawliteral";

html.replace("%LOGO_SRC%", logo_src);
  return html;
}

// --- Webserver Handler ---

void handleToggle() {
  if (!server.hasArg("pin")) return server.send(400, "text/plain", "Missing pin parameter");
  int id = server.arg("pin").toInt();
  if (id < 0 || id >= pinCount) return server.send(400, "text/plain", "Invalid pin ID");

  // Berechne aktuelle Gesamtleistung
  float totalPower = 0;
  for (size_t i = 0; i < pinCount; i++) {
    if (digitalRead(outputPins[i].pin) == outputPins[i].activeState) {
      totalPower += outputPins[i].wattage;
    }
  }

  // Wenn das Licht noch nicht eingeschaltet ist, füge seine Leistung hinzu
  if (digitalRead(outputPins[id].pin) != outputPins[id].activeState) {
    totalPower += outputPins[id].wattage;
  }

  // Überprüfe die Leistungsgrenze
  if (totalPower > 60.0) {
    server.send(200, "application/json", "{\"status\":\"error\",\"message\":\"Leistungsgrenze überschritten\",\"currentPower\":" + String(totalPower) + "}");
    return;
  }

  // Wenn alles in Ordnung ist, schalte das Licht um
  uint8_t state = digitalRead(outputPins[id].pin);
  uint8_t newState = (state == outputPins[id].activeState) ? !outputPins[id].activeState : outputPins[id].activeState;
  digitalWrite(outputPins[id].pin, newState);

  server.send(200, "application/json", "{\"status\":\"success\",\"state\":" + String(digitalRead(outputPins[id].pin) == outputPins[id].activeState ? 1 : 0) + "}");
}


void handleBattery() {
  getBatteryStatus();
  String json = "{";
  json += "\"percent\":" + String(batteryPercent) + ",";
  json += "\"voltage\":" + String(batteryVoltage, 2) + ",";
  json += "\"mode\":\"" + String(isAPMode ? "ap" : "wifi") + "\"";
  json += "}";
  
  server.send(200, "application/json", json);
}

void handleStatus() {
  String json = "[";
  for (size_t i = 0; i < pinCount; i++) {
    if (i > 0) json += ",";
    json += String(digitalRead(outputPins[i].pin) == outputPins[i].activeState ? 1 : 0);
  }
  json += "]";
  server.send(200, "application/json", json);
}
void handleSettings() {
  if (server.hasArg("duration") && server.hasArg("ssid") && server.hasArg("password")) {
    // Testdauer speichern
    testDuration = server.arg("duration").toInt();
    saveTestDuration(testDuration);  // Im Flash speichern
    
    // Prüfen ob WiFi-Daten geändert wurden
    String newSSID = server.arg("ssid");
    String newPassword = server.arg("password");
    bool wifiChanged = (newSSID != saved_ssid) || (newPassword != saved_password);
    
    // WiFi-Daten speichern
    saveWiFiCredentials(newSSID, newPassword);
    
    if (wifiChanged) {
      server.send(200, "application/json", "{\"status\":\"success\",\"restart\":true,\"message\":\"Einstellungen gespeichert! Neustart wegen WiFi-Änderung...\"}");
      delay(1000);
      ESP.restart();
    } else {
      server.send(200, "application/json", "{\"status\":\"success\",\"restart\":false,\"message\":\"Einstellungen gespeichert\"}");
    }
  } else {
    server.send(400, "text/plain", "Fehlende Parameter");
  }
}
void handleScanWifi() {
  if(isAPMode) {
      WiFi.softAPdisconnect(true);
      // In den STA-Modus wechseln
      WiFi.mode(WIFI_STA);
      WiFi.disconnect();
      delay(100); // Kurze Pause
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

  if(isAPMode) {
     // Wieder in AP+STA Modus zurück
    WiFi.mode(WIFI_AP_STA);
    WiFi.softAP(ap_ssid, ap_password);
  }

  server.send(200, "application/json", json);
  WiFi.scanDelete();
}

void handleManifest() {
  String manifest = String(R"({
    "name": "Lichttester",
    "short_name": "Lichter",
    "start_url": "/",
    "scope": "/",
    "display": "standalone",
    "orientation": "portrait",
    "theme_color": "#6200EE",
    "background_color": "#ECEFF1",
    "icons": [
      {
        "src": "data:image/png;base64,)") + logo_192_base64 + String(R"(",
        "sizes": "192x192",
        "type": "image/png",
        "purpose": "any"
      },
      {
        "src": "data:image/png;base64,)") + logo_512_base64 + String(R"(",
        "sizes": "512x512",
        "type": "image/png",
        "purpose": "any"
      }
    ]
  })");
  
//  server.sendHeader("Cache-Control", "no-cache, no-store, must-revalidate");
//  server.sendHeader("Pragma", "no-cache");
//  server.sendHeader("Expires", "0");
  server.send(200, "application/json", manifest);
}
// Service Worker Handler
void handleServiceWorker() {
  String js = R"(
    const CACHE_NAME = 'lichttester-final-v2';
    const ASSETS = [
      '/',
      '/index.html',
      '/manifest.json',
      '/?source=pwa'
    ];

    self.addEventListener('install', (e) => {
      e.waitUntil(
        caches.open(CACHE_NAME)
          .then(cache => cache.addAll(ASSETS))
          .then(() => self.skipWaiting())
      );
    });

    self.addEventListener('fetch', (e) => {
      e.respondWith(
        caches.match(e.request)
          .then(response => response || fetch(e.request))
      );
    });
  )";
  server.send(200, "application/javascript", js);
}

void handleRoot() {
    // HTTPS Umleitung (wenn unterstützt)
  if(server.header("X-Forwarded-Proto") == "http") {
    server.sendHeader("Location", "https://" + server.header("Host") + server.uri());
    server.send(301);
    return;
  }
  server.send(200, "text/html", generatePage());
}

void setupOTA() {
  // Hostname setzen
  ArduinoOTA.setHostname(DEVICE_HOSTNAME);
  
  // Passwort setzen (empfohlen!)
  ArduinoOTA.setPassword("admin"); // Setzen Sie ein sicheres Passwort
  
  // Callbacks für OTA-Events
  ArduinoOTA.onStart([]() {
    String type;
    if (ArduinoOTA.getCommand() == U_FLASH) {
      type = "sketch";
    } else { // U_SPIFFS
      type = "filesystem";
    }
    
    // NOTE: wenn Sie SPIFFS aktualisieren, sollte es gemountet sein mit SPIFFS.end()
    Serial.println("OTA Update Start: " + type);
    
    // Alle Lichter ausschalten während des Updates
    for(size_t i = 0; i < pinCount; i++) {
      digitalWrite(outputPins[i].pin, outputPins[i].activeState == HIGH ? LOW : HIGH);
    }
  });
  
  ArduinoOTA.onEnd([]() {
    Serial.println("\nOTA Update Complete!");
  });
  
  ArduinoOTA.onProgress([](unsigned int progress, unsigned int total) {
    Serial.printf("Progress: %u%%\r", (progress / (total / 100)));
  });
  
  ArduinoOTA.onError([](ota_error_t error) {
    Serial.printf("Error[%u]: ", error);
    if (error == OTA_AUTH_ERROR) Serial.println("Auth Failed");
    else if (error == OTA_BEGIN_ERROR) Serial.println("Begin Failed");
    else if (error == OTA_CONNECT_ERROR) Serial.println("Connect Failed");
    else if (error == OTA_RECEIVE_ERROR) Serial.println("Receive Failed");
    else if (error == OTA_END_ERROR) Serial.println("End Failed");
    
    // Bei Fehler ESP neustarten nach 5 Sekunden
    delay(5000);
    ESP.restart();
  });
  
  ArduinoOTA.begin();
  Serial.println("OTA ready");
}
// --- Setup und Loop ---

void setup() {
  Serial.begin(115200);
  EEPROM.begin(EEPROM_SIZE);

  // Versionhinweis ausgeben
  Serial.println(F("\n\n==================================="));
  Serial.print(F("TrailLight Pro Firmware v"));
  Serial.println(FW_VERSION);
  Serial.print(F("Build: "));
  Serial.println(BUILD_DATE);
  Serial.println(F("==================================="));

  // Testdauer aus EEPROM laden
  testDuration = loadTestDuration();
  //setup Battery pin
  analogReadResolution(12);       // 12-Bit-ADC (0-4095)

  WiFi.setAutoReconnect(true);
  WiFi.persistent(true);
  
  connectToWiFi();
  setupOTA();

  setupPins();

  if (MDNS.begin(DEVICE_HOSTNAME)) {
    Serial.println("MDNS responder started");
  }

  server.on("/", handleRoot);
  server.on("/toggle", handleToggle);
  server.on("/status", handleStatus);
  server.on("/battery", handleBattery);
  server.on("/manifest.json", handleManifest);
  server.on("/sw.js", handleServiceWorker);
  server.on("/saveall", HTTP_POST, handleSettings);
  server.on("/scanwifi", handleScanWifi);

  server.begin();
}

void loop() {
  server.handleClient();
  dnsServer.processNextRequest(); // DNS-Anfragen bearbeiten
  ArduinoOTA.handle();
}
