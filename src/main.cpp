#include <Arduino.h>
#include <WiFi.h>
#include <ESPAsyncWebServer.h>
#include <AsyncTCP.h>
#include <EEPROM.h>
#include "logo.h"
#include "SPIFFS.h"
#include <ESPmDNS.h>
// EEPROM-Konfiguration
#define EEPROM_SIZE 512
#define SSID_ADDR 0
#define PASS_ADDR 32
#define TEST_DURATION_ADDR 96  // Nach SSID (32) und Passwort (64)

#define DEVICE_HOSTNAME "TrailLightPro"
// Versionierung
const char* FW_VERSION = "2025.5.00930";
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

AsyncWebServer server(80);
bool isAPMode = false;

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

// RGB LED Pins (gemeinsame Kathode)
#define RGB_RED_PIN 4
#define RGB_GREEN_PIN 0
#define RGB_BLUE_PIN 2

// Statusdefinitionen
enum SystemStatus {
  STATUS_BOOTING,      // Blau während des Starts
  STATUS_WIFI_CONNECTED, // Grün im Betrieb
  STATUS_AP_MODE,      // Hellblau im AP-Modus
  STATUS_LOW_BATTERY,  // Orange bei niedrigem Akku
  STATUS_ERROR,        // Rot bei Fehler
  STATUS_TEST_MODE     // Lila im Testmodus
};

SystemStatus currentStatus = STATUS_BOOTING;
bool inTestMode = false;

const size_t pinCount = sizeof(outputPins) / sizeof(OutputPin);
unsigned int testDuration = 3;
//DNSServer dnsServer;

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

void setRgbColor(uint8_t r, uint8_t g, uint8_t b) {
  // Invertiert, da gemeinsame Kathode
  analogWrite(RGB_RED_PIN, r);
  analogWrite(RGB_GREEN_PIN, g);
  analogWrite(RGB_BLUE_PIN, b);
}

void updateStatusLed() {
  Serial.print("Farbe: ");
  Serial.println(currentStatus);
  if (inTestMode) {
    setRgbColor(255, 0, 255); // Lila für Testmodus
    return;
  }

  switch(currentStatus) {
    case STATUS_BOOTING:
      setRgbColor(0, 0, 100); // Blau
      break;
    case STATUS_WIFI_CONNECTED:
      setRgbColor(0, 100, 0); // Grün
      break;
    case STATUS_AP_MODE:
      setRgbColor(0, 100, 100); // Cyan
      break;
    case STATUS_LOW_BATTERY:
      setRgbColor(100, 10, 0); // Orange
      break;
    case STATUS_ERROR:
      setRgbColor(100, 0, 0); // Rot
      break;
    case STATUS_TEST_MODE:
      setRgbColor(100, 0, 100); // Lila
      break;
    default:
      setRgbColor(100, 100, 100); // Weiß (unbekannter Status)
  }
}
void heartbeat() {
  static unsigned long lastBlink = 0;
  static bool ledState = false;
  
  // Nur blinken, wenn alles normal ist
  if(currentStatus == STATUS_WIFI_CONNECTED || currentStatus == STATUS_AP_MODE) {
    if(millis() - lastBlink > 1000) {
      ledState = !ledState;
      if(ledState) {
        // Leicht dimmen für Heartbeat-Effekt
        if(currentStatus == STATUS_WIFI_CONNECTED) {
          setRgbColor(0, 50, 0); // Dunkleres Grün
        } else {
          setRgbColor(0, 50, 50); // Dunkleres Cyan
        }
      } else {
        updateStatusLed(); // Zurück zur normalen Farbe
      }
      lastBlink = millis();
    }
  }
}
String getBatteryStatus() {
  int rawValue = analogRead(BATTERY_PIN);
  batteryVoltage = (rawValue * 3.3) / 4095.0;
  batteryPercent = 100.0 * (batteryVoltage - VOLTAGE_MIN) / (VOLTAGE_MAX - VOLTAGE_MIN);
  batteryPercent = constrain(batteryPercent, 0, 100);
  Serial.print("akku: ");
  Serial.println(batteryPercent);
    // Akkustatus aktualisieren
  if(batteryPercent < 20 && currentStatus != STATUS_LOW_BATTERY) {
    currentStatus = STATUS_LOW_BATTERY;
    updateStatusLed();
  } else if(batteryPercent >= 20 && currentStatus == STATUS_LOW_BATTERY) {
    currentStatus = isAPMode ? STATUS_AP_MODE : STATUS_WIFI_CONNECTED;
    updateStatusLed();
  }
  
  return String(batteryPercent, 1) + "% (" + String(batteryVoltage, 2) + "V)";
}

void setupAccessPoint() {
  WiFi.softAPdisconnect(true); // Zuerst bestehende Verbindung trennen
  delay(100);
  
  if(!WiFi.softAP(ap_ssid, ap_password)) {
    Serial.println("AP-Erstellung fehlgeschlagen! Neuer Versuch...");
    currentStatus = STATUS_ERROR;
    updateStatusLed();
    delay(1000);
    ESP.restart(); // Hartes Reset als Fallback
  }
  WiFi.softAPsetHostname(DEVICE_HOSTNAME);  
  currentStatus = STATUS_AP_MODE;
  updateStatusLed();
  Serial.println("AP-Modus aktiv");
  Serial.print("AP Hostname: ");
  Serial.println(WiFi.softAPgetHostname());
  Serial.print("AP IP: ");
  Serial.println(WiFi.softAPIP());
  isAPMode = true;
  
  // DNS-Server für bessere Erreichbarkeit
  //dnsServer.start(53, "*", WiFi.softAPIP());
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
        currentStatus = STATUS_WIFI_CONNECTED;
        updateStatusLed();

        Serial.println("\nWiFi verbunden! AP als Fallback aktiv");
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

  return html;
}

// --- Webserver Handler ---

void handleToggle(AsyncWebServerRequest *request) {
  // Parameter prüfen
  if(!request->hasParam("pin")) {
    request->send(400, "text/plain", "Missing pin parameter");
    return;
  }
  
  int id = request->getParam("pin")->value().toInt();
  if(id < 0 || id >= pinCount) {
    request->send(400, "text/plain", "Invalid pin ID");
    return;
  }
  // Wenn Testmodus aktiv, Status-LED aktualisieren
  if(request->hasParam("testmode")) {
    inTestMode = true;
    updateStatusLed();
    // Nach 5 Sekunden wieder normalen Status anzeigen
    delay(5000);
    inTestMode = false;
    updateStatusLed();
  }
  // Berechne aktuelle Gesamtleistung
  float totalPower = 0;
  for(size_t i = 0; i < pinCount; i++) {
    if(digitalRead(outputPins[i].pin) == outputPins[i].activeState) {
      totalPower += outputPins[i].wattage;
    }
  }

  // Wenn das Licht noch nicht eingeschaltet ist, füge seine Leistung hinzu
  if(digitalRead(outputPins[id].pin) != outputPins[id].activeState) {
    totalPower += outputPins[id].wattage;
  }

  // Überprüfe die Leistungsgrenze
  if(totalPower > 60.0) {
    String jsonResponse = "{\"status\":\"error\",\"message\":\"Leistungsgrenze überschritten\",\"currentPower\":" + String(totalPower) + "}";
    request->send(200, "application/json", jsonResponse);
    return;
  }
  // Wenn alles in Ordnung ist, schalte das Licht um
  uint8_t state = digitalRead(outputPins[id].pin);
  uint8_t newState = (state == outputPins[id].activeState) ? !outputPins[id].activeState : outputPins[id].activeState;
  digitalWrite(outputPins[id].pin, newState);
  
  // Erfolgsmeldung senden
  request->send(200, "application/json", "{\"status\":\"success\",\"state\":" + String(digitalRead(outputPins[id].pin) == outputPins[id].activeState ? 1 : 0) + "}");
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
  // JSON-Response aufbauen
  String json = "[";
  for(size_t i = 0; i < pinCount; i++) {
    if(i > 0) json += ",";
    json += String(digitalRead(outputPins[i].pin) == outputPins[i].activeState ? "1" : "0");
  }
  json += "]";
  
  // Response senden
  request->send(200, "application/json", json);
}

void handleSettings(AsyncWebServerRequest *request) {
    // Check for required parameters
  if (!request->hasParam("duration", true) || 
      !request->hasParam("ssid", true) || 
      !request->hasParam("password", true)) {
    request->send(400, "text/plain", "Fehlende Parameter");
    return;
  }
  // Get parameters (true = look in POST body)
  int newDuration = request->getParam("duration", true)->value().toInt();
  String newSSID = request->getParam("ssid", true)->value();
  String newPassword = request->getParam("password", true)->value();

  // Save test duration
  testDuration = newDuration;
  saveTestDuration(testDuration);
  
  // Check if WiFi credentials changed
  bool wifiChanged = (newSSID != saved_ssid) || (newPassword != saved_password);
  
  // Save WiFi credentials
  saveWiFiCredentials(newSSID, newPassword);
  
  if (wifiChanged) {
    request->send(200, "application/json", "{\"status\":\"success\",\"restart\":true,\"message\":\"Einstellungen gespeichert! Neustart wegen WiFi-Änderung...\"}");
    delay(1000);
    ESP.restart();
  } else {
    request->send(200, "application/json", "{\"status\":\"success\",\"restart\":false,\"message\":\"Einstellungen gespeichert\"}");
  }

}
void handleScanWifi(AsyncWebServerRequest *request) {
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

  request -> send(200, "application/json", json);
  WiFi.scanDelete();
}

// Handler für die CSS-Datei
void handleCSS(AsyncWebServerRequest *request) {
  // Check if file exists
  if(SPIFFS.exists("/style.min.css")) {
    // Stream the file directly from SPIFFS
    request->send(SPIFFS, "/style.min.css", "text/css");
  } else {
    request->send(404, "text/plain", "CSS not found");
  }
}
void handleLogo192(AsyncWebServerRequest *request) {
  if(SPIFFS.exists("/logo-192.png")) {
    AsyncWebServerResponse *response = request->beginResponse(SPIFFS, "/logo-192.png", "image/png");
    // Cache für 30 Tage (2592000 Sekunden)
    response->addHeader("Cache-Control", "public, max-age=2592000, immutable");
    response->addHeader("Expires", "2592000");
    
    request->send(response);

  } else {
    request->send(404, "text/plain", "192px logo not found");
  }
}

void handleLogo512(AsyncWebServerRequest *request) {
  if(SPIFFS.exists("/logo-512.png")) {
    request->send(SPIFFS, "/logo-512.png", "image/png");
  } else {
    request->send(404, "text/plain", "512px logo not found");
  }
}

void handleManifest(AsyncWebServerRequest *request) {
  // Dynamisches Manifest mit echten Dateipfaden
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
      {
        "src": "logo-192.png",
        "sizes": "192x192",
        "type": "image/png",
        "purpose": "any"
      },
      {
        "src": "logo-512.png",
        "sizes": "512x512",
        "type": "image/png",
        "purpose": "any"
      }
    ]
  })";
  
  request->send(200, "application/manifest+json", manifest);
}
//  server.sendHeader("Cache-Control", "no-cache, no-store, must-revalidate");
//  server.sendHeader("Pragma", "no-cache");
//  server.sendHeader("Expires", "0");

// Service Worker Handler
void handleServiceWorker(AsyncWebServerRequest *request) {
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
  request->send(200, "application/javascript", js);
}

void handleRoot(AsyncWebServerRequest *request) {
  // HTTPS-Umleitung prüfen
  if(request->header("X-Forwarded-Proto") == "http") {
    String redirectUrl = "https://" + request->header("Host") + request->url();
    AsyncWebServerResponse *response = request->beginResponse(301);
    response->addHeader("Location", redirectUrl);
    request->send(response);
    return;
  }
  
  // Normale Antwort
  request->send(200, "text/html", generatePage());
}

void setup() {
  Serial.begin(115200);
  EEPROM.begin(EEPROM_SIZE);

  // RGB LED Pins initialisieren
  pinMode(RGB_RED_PIN, OUTPUT);
  pinMode(RGB_GREEN_PIN, OUTPUT);
  pinMode(RGB_BLUE_PIN, OUTPUT);
  setRgbColor(0, 0, 255); // Blau während des Starts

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

  // SPIFFS nur initialisieren, aber keine Datei vorab erstellen
  if(!SPIFFS.begin(true)) {
    Serial.println("SPIFFS Mount Failed");
  }

  WiFi.setAutoReconnect(true);
  WiFi.persistent(true);
  
  connectToWiFi();
  setupPins();

  // mDNS initialisieren
  if (!MDNS.begin(DEVICE_HOSTNAME)) {
    Serial.println("Error setting up MDNS responder!");
  } else {
    Serial.println("mDNS responder started");
    Serial.print("You can now access the device at http://");
    Serial.print(DEVICE_HOSTNAME);
    Serial.println(".local");
  }


  server.on("/", HTTP_GET, handleRoot);
  server.on("/toggle", HTTP_GET, handleToggle);
  server.on("/status",HTTP_GET, handleStatus);
  server.on("/battery",HTTP_GET, handleBattery);
  server.on("/manifest.json",HTTP_GET, handleManifest);
  server.on("/sw.js",HTTP_GET,  handleServiceWorker);
  server.on("/saveall", HTTP_POST, handleSettings);
  server.on("/scanwifi",HTTP_GET, handleScanWifi);
  server.on("/style.css",HTTP_GET, handleCSS);

    // Neue Handler für die Bilder
  server.on("/logo-192.png", HTTP_GET, handleLogo192);
  server.on("/logo-512.png", HTTP_GET, handleLogo512);
  server.begin();
}

void loop() {
  heartbeat();
    // Alle 30 Sekunden den Akkustatus prüfen
  static unsigned long lastBatteryCheck = 0;
  if(millis() - lastBatteryCheck > 30000) {
    getBatteryStatus();
    lastBatteryCheck = millis();
  }
  
}
