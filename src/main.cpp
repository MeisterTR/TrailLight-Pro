#include <Arduino.h>
#include <WiFi.h>
#include <ESPAsyncWebServer.h>
#include <AsyncTCP.h>
#include <EEPROM.h>
#include "logo.h"
#include "SPIFFS.h"
#include <ESPmDNS.h>
#include <esp_sleep.h>
#include <driver/gpio.h>
#include "tlp_ble.h"

// ======================= EEPROM-Konfiguration =======================
#define EEPROM_SIZE 512
#define SSID_ADDR 0
#define PASS_ADDR 32
#define TEST_DURATION_ADDR 96
#define SHUTOFF_ADDR 97           // Ruhezeit in Minuten, 0 = aus
#define MAGIC_ADDR 101
#define MAGIC_VALUE 0x42
// Ab Adresse 110 liegt die Fernbedienung (eigenes Magic, s. tlp_ble.cpp).
#define MAX_TOTAL_POWER 60.0f

#define DEVICE_HOSTNAME "TrailLightPro"

// ======================= Versionierung =======================
const char* FW_VERSION = "2026.09.0212";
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
  const char* uiLabel;   // Kurzform für die Oberfläche
  const char* uiClass;   // Leuchtenart -> Farbe
  const char* uiBadge;   // amtliche Kennzeichnung
};

// `name` bleibt unangetastet: daran hängen die BLE-Tastenbelegung und die
// Auswahlfelder im Einstellungsdialog.
// Badges sind die amtlichen Kennzeichnungen: S1 Bremsleuchte,
// F Nebelschlussleuchte, AR Rückfahrscheinwerfer.
OutputPin outputPins[] = {
  // Pin, Name, Active State, Leistung (W), UI-Label, UI-Klasse, Badge
  {32, "Schlusslicht links",    HIGH, 10.0, "Schlusslicht", "",        "L"},
  {33, "Schlusslicht rechts",   HIGH, 10.0, "Schlusslicht", "",        "R"},
  {25, "Blinker links",         HIGH, 21.0, "Blinker",      "l-turn",  "L"},
  {26, "Blinker rechts",        HIGH, 21.0, "Blinker",      "l-turn",  "R"},
  {12, "Bremslicht",            HIGH, 42.0, "Bremslicht",   "l-brake", "S1"},
  {27, "Nebelschlussleuchte",   HIGH, 21.0, "Nebelschluss", "l-fog",   "F"},
  {14, "Rückfahrscheinwerfer",  HIGH, 16.0, "Rückfahr",     "l-rev",   "AR"}
};

const size_t pinCount = sizeof(outputPins) / sizeof(OutputPin);
unsigned int testDuration = 3;

// ======================= Batterieschutz: Ruheabschaltung =======================
// Zweck: das Gerät hat einen externen Ein/Aus-Schalter. Wird das Ausschalten
// vergessen, soll der Akku nicht leerlaufen. Dann sind die Lampen längst aus
// — der Verbraucher ist der ESP32 selbst mit WLAN und BLE (grob 0,4–0,8 W).
// Deshalb geht er in den Tiefschlaf und nicht bloß die Ausgänge aus.
//
// Es ist bewusst KEINE Weckquelle gesetzt: geweckt wird über den externen
// Schalter, also aus und wieder ein. Genau der Handgriff, der ohnehin ansteht.
//
// Gemessen wird ab der letzten bewussten Handlung — Schaltvorgang am
// Webinterface, Tastendruck auf der Fernbedienung, Testlauf oder Speichern.
// Das Statuspolling einer offenen Seite zählt absichtlich NICHT mit, sonst
// hielte ein vergessenes Handy in der Hosentasche das Gerät ewig wach.
#define SHUTOFF_DEFAULT 10        // Minuten
#define SHUTOFF_MAX     120
unsigned int  shutoffMinutes     = SHUTOFF_DEFAULT;
unsigned long lastSwitchActivity = 0;

// ======================= Ausgänge: gemeinsame Schalt-Logik =======================
// Webinterface und Fernbedienung gehen beide hier durch, damit die
// Leistungsgrenze fuer beide Wege gilt.

bool outputIsOn(size_t i) {
  return digitalRead(outputPins[i].pin) == outputPins[i].activeState;
}

// Wann wurde der Ausgang eingeschaltet? Basis fuer den Lastabwurf.
unsigned long outputOnSince[pinCount] = { 0 };

void setOutput(size_t i, bool on) {
  bool was = outputIsOn(i);
  digitalWrite(outputPins[i].pin,
               on ? outputPins[i].activeState : !outputPins[i].activeState);
  if (on && !was) outputOnSince[i] = millis();
}

// Klartextliste der Lampen in einer Bitmaske.
String namesForMask(uint8_t mask) {
  String s;
  for (size_t i = 0; i < pinCount; i++) {
    if (!(mask & (1 << i))) continue;
    if (s.length()) s += ", ";
    s += outputPins[i].name;
  }
  return s;
}

// Bitmaske der aktuell eingeschalteten Ausgänge (Bit i = outputPins[i]).
uint8_t currentStateMask() {
  uint8_t mask = 0;
  for (size_t i = 0; i < pinCount; i++) if (outputIsOn(i)) mask |= (1 << i);
  return mask;
}

float powerForMask(uint8_t mask) {
  float total = 0;
  for (size_t i = 0; i < pinCount; i++) if (mask & (1 << i)) total += outputPins[i].wattage;
  return total;
}

// Setzt die Ausgänge auf `target`. Reisst das die Leistungsgrenze, wird so
// lange das am längsten brennende Licht abgeworfen, bis es wieder passt.
// `protect` schützt die gerade angeforderten Lampen vor dem Abwurf — sonst
// würde der Tastendruck sich selbst rückgängig machen.
// Gibt false zurück (und schaltet nichts), wenn auch nach dem Abwurf noch
// zu viel anliegt; `shedOut` nennt die abgeworfenen Lampen.
bool applyStateMask(uint8_t target, float* powerOut = nullptr,
                    uint8_t protect = 0, uint8_t* shedOut = nullptr) {
  uint8_t shed = 0;
  unsigned long now = millis();

  while (powerForMask(target) > MAX_TOTAL_POWER) {
    int           victim = -1;
    unsigned long oldest = 0;

    for (size_t i = 0; i < pinCount; i++) {
      if (!(target & (1 << i))) continue;   // aus, nichts abzuwerfen
      if (protect & (1 << i))   continue;   // gerade angefordert
      // Vorzeichenlose Differenz, damit der millis()-Überlauf nicht stört.
      unsigned long age = now - outputOnSince[i];
      if (victim < 0 || age > oldest) { oldest = age; victim = (int)i; }
    }
    if (victim < 0) break;                  // nichts mehr abzuwerfen

    target &= ~(1 << victim);
    shed   |=  (1 << victim);
  }

  float total = powerForMask(target);
  if (powerOut) *powerOut = total;
  if (shedOut)  *shedOut  = shed;
  if (total > MAX_TOTAL_POWER) return false;

  for (size_t i = 0; i < pinCount; i++) setOutput(i, (target & (1 << i)) != 0);
  // Jeder Schaltvorgang schiebt die Ruheabschaltung nach hinten.
  lastSwitchActivity = millis();
  return true;
}

// ======================= Fernbedienung: Aktionstabelle =======================
// Die IDs stehen im EEPROM und im Webinterface — bestehende Einträge nicht
// umnummerieren, nur hinten anhängen.
enum ActionKind : uint8_t { AK_NONE = 0, AK_TOGGLE, AK_ON, AK_OFF };

struct RemoteAction {
  const char* label;
  ActionKind  kind;
  uint8_t     mask;   // Bitmaske über outputPins
};

#define M_SL_L   (1 << 0)   // Schlusslicht links
#define M_SL_R   (1 << 1)   // Schlusslicht rechts
#define M_BL_L   (1 << 2)   // Blinker links
#define M_BL_R   (1 << 3)   // Blinker rechts
#define M_BREMSE (1 << 4)
#define M_NEBEL  (1 << 5)
#define M_RUECK  (1 << 6)
#define M_ALLE   0x7F

const RemoteAction remoteActions[] = {
  /*  0 */ { "— keine Funktion",        AK_NONE,   0 },
  /*  1 */ { "Schlusslicht links",      AK_TOGGLE, M_SL_L },
  /*  2 */ { "Schlusslicht rechts",     AK_TOGGLE, M_SL_R },
  /*  3 */ { "Blinker links",           AK_TOGGLE, M_BL_L },
  /*  4 */ { "Blinker rechts",          AK_TOGGLE, M_BL_R },
  /*  5 */ { "Bremslicht",              AK_TOGGLE, M_BREMSE },
  /*  6 */ { "Nebelschlussleuchte",     AK_TOGGLE, M_NEBEL },
  /*  7 */ { "Rückfahrscheinwerfer",    AK_TOGGLE, M_RUECK },
  /*  8 */ { "Schlusslichter umschalten", AK_TOGGLE, M_SL_L | M_SL_R },
  /*  9 */ { "Schlusslichter ein",      AK_ON,     M_SL_L | M_SL_R },
  /* 10 */ { "Schlusslichter aus",      AK_OFF,    M_SL_L | M_SL_R },
  /* 11 */ { "Warnblinker",             AK_TOGGLE, M_BL_L | M_BL_R },
  /* 12 */ { "Alles aus",               AK_OFF,    M_ALLE },
};
const size_t remoteActionCount = sizeof(remoteActions) / sizeof(RemoteAction);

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
#define STATUS_LED_PIN      2      // GPIO2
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
  // AP-Modus zuerst: dort ist der Stationsstatus immer WL_DISCONNECTED,
  // sonst gewinnt unten immer das "Verbinde"-Muster und PAT_AP_MODE waere
  // nie zu sehen.
  } else if (isAPMode) {
    selectPattern(&PAT_AP_MODE);
  } else if (WiFi.status() == WL_DISCONNECTED || WiFi.status() == WL_IDLE_STATUS) {
    selectPattern(&PAT_CONNECTING);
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

void saveShutoffMinutes(unsigned int minutes) {
  EEPROM.begin(EEPROM_SIZE);
  EEPROM.write(SHUTOFF_ADDR, (uint8_t)minutes);
  EEPROM.commit();
  EEPROM.end();
}

unsigned int loadShutoffMinutes() {
  EEPROM.begin(EEPROM_SIZE);
  uint8_t v = EEPROM.read(SHUTOFF_ADDR);
  EEPROM.end();
  // 0xFF = nie beschrieben (Geräte aus der Zeit vor dieser Funktion).
  // 0 ist eine gültige Wahl und heißt "keine Abschaltung".
  if (v == 0xFF || v > SHUTOFF_MAX) return SHUTOFF_DEFAULT;
  return v;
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
  // Nach einem Tiefschlaf koennen die Pegel noch festgehalten sein.
  gpio_deep_sleep_hold_dis();
  for (size_t i = 0; i < pinCount; i++) {
    gpio_hold_dis((gpio_num_t)outputPins[i].pin);
    pinMode(outputPins[i].pin, OUTPUT);
    digitalWrite(outputPins[i].pin, outputPins[i].activeState == HIGH ? LOW : HIGH);
  }
}

// Letzte abgelehnte Aktion, damit ein wirkungsloser Tastendruck im
// Webinterface nicht unerklärt bleibt.
String remoteLastError = "";
// Letzter Lastabwurf — Hinweis, keine Fehlermeldung.
String remoteLastNote = "";

// Wird aus TlpBle::loop() gerufen, also aus dem Arduino-loop() — nicht aus
// dem BLE-Host-Task. Hier darf gearbeitet werden.
void onRemoteButton(TlpButton button, uint8_t actionId) {
  if (actionId == 0 || actionId >= remoteActionCount) return;
  const RemoteAction& a = remoteActions[actionId];

  uint8_t before = currentStateMask();
  uint8_t target = before;

  switch (a.kind) {
    case AK_ON:     target |=  a.mask; break;
    case AK_OFF:    target &= ~a.mask; break;
    case AK_TOGGLE:
      // Gruppe: irgendetwas an -> alles aus, sonst alles an.
      if (before & a.mask) target &= ~a.mask;
      else                 target |=  a.mask;
      break;
    default: return;
  }

  if (target == before) return;

  float   power = 0;
  uint8_t shed  = 0;
  // Geschützt ist, was dieser Tastendruck gerade einschaltet.
  uint8_t protect = (uint8_t)(target & ~before);

  if (!applyStateMask(target, &power, protect, &shed)) {
    remoteLastError = String(a.label) + ": Leistungsgrenze überschritten ("
                    + String(power, 0) + " W von max. " + String(MAX_TOTAL_POWER, 0) + " W)";
    remoteLastNote = "";
    Serial.printf("[FB] %s -> %s abgelehnt, %.0f W > %.0f W\n",
                  tlpButtonName(button), a.label, power, MAX_TOTAL_POWER);
    return;
  }

  remoteLastError = "";
  if (shed) {
    remoteLastNote = namesForMask(shed) + " abgeschaltet (Leistungsgrenze)";
    Serial.printf("[FB] %s -> %s (%.0f W), abgeworfen: %s\n",
                  tlpButtonName(button), a.label, power, namesForMask(shed).c_str());
  } else {
    remoteLastNote = "";
    Serial.printf("[FB] %s -> %s (%.0f W)\n",
                  tlpButtonName(button), a.label, power);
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

// ======================= Tiefschlaf =======================
void enterDeepSleep() {
  Serial.printf("\n[AUTO] %u min ohne Bedienung - Tiefschlaf zum Akkuschutz\n",
                shutoffMinutes);
  Serial.println(F("[AUTO] Aufwecken: Geraet am Schalter aus und wieder ein."));

  applyStateMask(0);                 // Lampen aus, bevor irgendetwas einschläft

  // Die Ausgangspegel im Schlaf festhalten. Ohne das gehen die Pins in den
  // Hochohmzustand — bei aktiv-HIGH-Relais entscheidet dann die Beschaltung
  // der Platine, ob eine Lampe anzieht. Alle sieben Pins sind RTC-fähig,
  // der Halt funktioniert also für jeden davon.
  for (size_t i = 0; i < pinCount; i++) {
    gpio_hold_en((gpio_num_t)outputPins[i].pin);
  }
  gpio_deep_sleep_hold_en();

  // Kurzes Signal, damit man am Gerät sieht, was passiert ist.
  for (uint8_t i = 0; i < 3; i++) {
    analogWrite(STATUS_LED_PIN, LED_ON_DUTY); delay(90);
    analogWrite(STATUS_LED_PIN, 0);           delay(90);
  }

  WiFi.disconnect(true);
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_OFF);
  Serial.flush();

  // Ohne konfigurierte Weckquelle bleibt er liegen, bis Strom neu kommt.
  esp_deep_sleep_start();
}

// ======================= Netzwerk/Modi =======================
void setupAccessPoint() {
  WiFi.softAPdisconnect(true);
  delay(100);

  // Kanal 1 fest vorgeben, statt ihn dem Zufall (bzw. der Station) zu lassen.
  if (!WiFi.softAP(ap_ssid, ap_password, 1)) {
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

  // Station stilllegen, BEVOR der AP hochkommt.
  // Laesst man sie laufen, probiert sie wegen setAutoReconnect(true) endlos
  // weiter. AP und Station teilen sich aber eine Antenne und muessen auf
  // demselben Kanal arbeiten — die staendigen Verbindungsversuche reissen
  // den AP vom Kanal weg. softAP() meldet dann Erfolg, erreichbar ist er
  // trotzdem nicht.
  Serial.println("\nKeine WiFi-Verbindung - Station wird abgeschaltet");
  WiFi.setAutoReconnect(false);
  WiFi.disconnect(false, false);   // STA trennen, Radio an, NVS behalten
  WiFi.mode(WIFI_AP);              // nur AP -> fester Kanal, stabile Beacons
  delay(100);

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
  <meta name="theme-color" content="#14161a">
  <!-- iOS startet ueber "Zum Home-Bildschirm" auch ohne HTTPS ohne
       Adresszeile; Android braucht dafuer den Vollbild-Knopf. -->
  <meta name="apple-mobile-web-app-capable" content="yes">
  <meta name="apple-mobile-web-app-status-bar-style" content="black-translucent">
  <meta name="apple-mobile-web-app-title" content="TrailLight Pro">
  <link rel="manifest" href="/manifest.json">
  <link rel="stylesheet" href="/style.css">
  <script src="/script.js"></script>
  <link rel="icon" href="/logo-192.png" type="image/png">
  <title>TrailLight Pro</title>
</head>
<body>
<!-- Icon-Sprite. Ersatz fuer die Material-Icons-Schrift, die nie eingebunden
     war -- deshalb stand im Dialog woertlich "wifi" und "battery_full". -->
<svg style="display:none"><defs>
<symbol id="i-wifi" viewBox="0 0 24 24"><path d="M2 8.5a16 16 0 0 1 20 0M5.5 12.5a11 11 0 0 1 13 0M9 16.5a6 6 0 0 1 6 0"/><path d="M12 20h.01"/></symbol>
<symbol id="i-bat" viewBox="0 0 24 24"><rect x="2" y="8" width="16" height="9" rx="2"/><path d="M21 11v3"/></symbol>
<symbol id="i-bt" viewBox="0 0 24 24"><path d="m7 7 10 10-5 4V3l5 4L7 17"/></symbol>
<symbol id="i-link" viewBox="0 0 24 24"><path d="M10 13a5 5 0 0 0 7 0l3-3a5 5 0 0 0-7-7l-1 1"/><path d="M14 11a5 5 0 0 0-7 0l-3 3a5 5 0 0 0 7 7l1-1"/></symbol>
<symbol id="i-search" viewBox="0 0 24 24"><circle cx="11" cy="11" r="7"/><path d="m20 20-3.5-3.5"/></symbol>
<symbol id="i-full" viewBox="0 0 24 24"><path d="M4 9V4h5M20 9V4h-5M4 15v5h5M20 15v5h-5"/></symbol>
<symbol id="i-exit" viewBox="0 0 24 24"><path d="M9 4v5H4M15 4v5h5M9 20v-5H4M15 20v-5h5"/></symbol>
</defs></svg>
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
    <!-- Vollbild blendet die Adresszeile aus. Braucht eine Nutzergeste, geht
         also nur per Knopf - dafuer ohne HTTPS. Versteckt sich selbst, wenn
         der Browser die Fullscreen-API nicht kann (z. B. iOS Safari). -->
    <button class="settings-btn" id="fsBtn" onclick="toggleFullscreen()"
            aria-label="Vollbild" hidden>
      <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"
           stroke-linecap="round" stroke-linejoin="round"><use href="#i-full" id="fsIcon"/></svg>
    </button>
    <button class="settings-btn" onclick="openSettings()" aria-label="Einstellungen">
      <svg viewBox="0 0 24 24"><path d="M12 15.5A3.5 3.5 0 1 1 15.5 12 3.5 3.5 0 0 1 12 15.5zm7.4-2.5a7.6 7.6 0 0 0 0-2l2-1.6-2-3.4-2.4 1a7.6 7.6 0 0 0-1.7-1l-.4-2.5h-4l-.4 2.5a7.6 7.6 0 0 0-1.7 1l-2.4-1-2 3.4 2 1.6a7.6 7.6 0 0 0 0 2l-2 1.6 2 3.4 2.4-1a7.6 7.6 0 0 0 1.7 1l.4 2.5h4l.4-2.5a7.6 7.6 0 0 0 1.7-1l2.4 1 2-3.4z"/></svg>
    </button>
  </div>
</header>
<div id="wifiModal" class="modal">
  <div class="modal-header">
    <h3 style="color: var(--accent);">Verfügbare WiFi-Netzwerke</h3>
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
    <h3 style="color: var(--accent);">Einstellungen</h3>
    <button class="close-btn" onclick="closeModal()">&times;</button>
  </div>
  <div class="modal-content">
    <div style="display: flex; justify-content: center; gap: 16px; margin-bottom: 24px; flex-wrap: wrap;">
      <div class="mdc-chip" style="background-color: )rawliteral";
  html += (isAPMode ? "var(--warn-bg)" : "var(--ok-bg)");
  html += R"rawliteral(;"><div class="mdc-chip__icon mdc-chip__icon--leading" style="color: )rawliteral";
  html += (isAPMode ? "var(--warn)" : "var(--ok)");
  // AP und Station teilen sich dasselbe Symbol; unterschieden wird ueber
  // die Farbe und den Text daneben.
  html += R"rawliteral(;"><svg class="ic"><use href="#i-wifi"/></svg></div><div class="mdc-chip__text">)rawliteral";
  html += (isAPMode ? "AP-Modus" : "WLAN: " + saved_ssid);
  html += R"rawliteral(</div></div>
      <div class="mdc-chip battery-chip" style="background-color: var(--ok-bg);">
        <div class="mdc-chip__icon mdc-chip__icon--leading" style="color: var(--ok);">
          <svg class="ic"><use href="#i-bat"/></svg>
        </div>
        <div class="mdc-chip__text">)rawliteral";
  // War ein JS-Template-Literal in einem C++-Rohstring: der Text
  // "${String((batteryVoltage * 6), 2)}V" stand woertlich auf der Seite,
  // bis das JavaScript ihn ueberschrieben hat.
  html += String(batteryVoltage * 6, 2) + "V";
  html += R"rawliteral(</div>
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
    <div class="input-container">
      <div class="mdc-text-field">
        <label class="mdc-text-field__label">Ruhe-Abschaltung (Min., 0 = nie)</label>
        <input type="number" id="shutoffMinutes" class="mdc-text-field__input" min="0" max=")rawliteral";
  html += String(SHUTOFF_MAX);
  html += R"rawliteral(" value=")rawliteral";
  html += String(shutoffMinutes);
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
    <button class="mdc-button primary" onclick="saveAllSettings()">
      <span class="mdc-button__label">Einstellungen speichern</span>
    </button>
    <!-- Fernbedienung: Inhalt baut script.js aus /remote/config -->
    <div id="remoteSection" style="margin-top: 28px;"></div>
  </div>
</div>
<div id="bleModal" class="modal">
  <div class="modal-header">
    <h3 style="color: var(--accent);">Fernbedienung suchen</h3>
    <button class="close-btn" onclick="document.getElementById('bleModal').style.display='none'">&times;</button>
  </div>
  <div class="modal-content">
    <p style="text-align:center; font-size:14px; color:var(--muted); margin-top:0;">
      Remote in den Pairing-Modus bringen und sicherstellen, dass sie
      <b>nicht</b> mit dem Handy verbunden ist.
    </p>
    <button class="mdc-button" onclick="scanBleDevices()" style="margin-bottom: 20px;">
      <span class="mdc-button__label">Geräte suchen</span>
    </button>
    <div id="bleList" style="width: 100%; max-height: 300px; overflow-y: auto;"></div>
  </div>
</div>
<div id="warningModal" class="modal">
  <div class="modal-header">
    <h3 style="color: var(--danger);">Warnung!</h3>
    <button class="close-btn" onclick="closeWarningModal()">&times;</button>
  </div>
  <div class="modal-content">
    <p id="warningMessage" style="text-align: center; font-size: 18px; margin-bottom: 20px;">
      Die maximale Leistung von 60W wurde überschritten!
    </p>
    <p id="currentPower" style="text-align: center; font-size: 16px; color: var(--muted);">
      Aktuelle Leistung: <span id="powerValue">0</span>W
    </p>
    <button class="mdc-button danger" onclick="closeWarningModal()">
      <span class="mdc-button__label">Verstanden</span>
    </button>
  </div>
</div>
<div class="container">
  <!-- Der Fortschritt laeuft als Fuellung IM Knopf (CSS-Variable --p), nicht
       als eigene Leiste darueber: kein Layoutsprung beim Start, und im
       Ruhezustand ist --p:0 und damit nichts zu sehen.
       Die Beschriftung steht in einem span, weil sie ueber der Fuellung
       liegen muss - und weil das JavaScript sonst den Fuell-Knoten
       ueberschreiben wuerde. -->
  <button class="testbtn" id="testAllBtn" onclick="startTestMode()">
    <span id="testLabel">Testlauf starten</span>
  </button>
)rawliteral";

  for (size_t i = 0; i < pinCount; i++) {
    html += "<button class=\"button ";
    html += outputPins[i].uiClass;
    html += "\" id=\"btn" + String(i) + "\" onclick=\"togglePin(" + String(i) + ")\"";
    html += " aria-pressed=\"false\">";
    html += outputPins[i].uiLabel;
    html += "<b>";
    html += outputPins[i].uiBadge;
    html += "</b></button>\n";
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

  uint8_t before = currentStateMask();
  uint8_t bit    = (uint8_t)(1 << id);
  uint8_t target;

  // Optionales state=0|1 setzt gezielt, ohne Parameter wird umgeschaltet.
  // Der Testlauf braucht das: reines Umschalten dreht eine bereits
  // brennende Leuchte genau falsch herum.
  if (request->hasParam("state")) {
    target = (request->getParam("state")->value().toInt() != 0)
             ? (uint8_t)(before | bit)
             : (uint8_t)(before & ~bit);
  } else {
    target = (uint8_t)(before ^ bit);
  }

  uint8_t protect = (uint8_t)(target & ~before);   // was gerade angefordert wird

  float   totalPower = 0;
  uint8_t shed       = 0;
  if (!applyStateMask(target, &totalPower, protect, &shed)) {
    request->send(200, "application/json",
                  "{\"status\":\"error\",\"message\":\"Leistungsgrenze überschritten\",\"currentPower\":"
                  + String(totalPower) + "}");
    return;
  }

  String json = "{\"status\":\"success\",\"state\":";
  json += String(outputIsOn(id) ? 1 : 0);
  json += ",\"power\":" + String(totalPower, 0);
  json += ",\"shed\":\"" + namesForMask(shed) + "\"}";
  request->send(200, "application/json", json);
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
    json += String(outputIsOn(i) ? "1" : "0");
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

  // Optional, damit ein aelterer Client den Wert nicht ungewollt loescht.
  if (request->hasParam("shutoff", true)) {
    long v = request->getParam("shutoff", true)->value().toInt();
    if (v < 0) v = 0;
    if (v > SHUTOFF_MAX) v = SHUTOFF_MAX;
    shutoffMinutes = (unsigned int)v;
    saveShutoffMinutes(shutoffMinutes);
    lastSwitchActivity = millis();     // neue Frist ab jetzt
    Serial.printf("Ruheabschaltung: %s\n",
                  shutoffMinutes ? (String(shutoffMinutes) + " min").c_str() : "aus");
  }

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

// Der Scan darf den AP nicht abschalten: das Handy haengt daran, die Antwort
// kaeme sonst nie an. Und er darf nicht blockieren — dieser Handler laeuft im
// AsyncTCP-Task. Also asynchron scannen und den Fortschritt abfragen lassen.
void handleScanWifi(AsyncWebServerRequest *request) {
  int n = WiFi.scanComplete();

  if (n == WIFI_SCAN_RUNNING) {
    request->send(200, "application/json", "{\"scanning\":true,\"networks\":[]}");
    return;
  }

  if (n == WIFI_SCAN_FAILED) {          // noch keiner gelaufen -> starten
    // Zum Scannen muss die Station aktiv sein; der AP bleibt dabei stehen.
    if (WiFi.getMode() == WIFI_AP) WiFi.mode(WIFI_AP_STA);
    WiFi.scanNetworks(true);            // true = asynchron
    request->send(200, "application/json", "{\"scanning\":true,\"networks\":[]}");
    return;
  }

  String json = "{\"scanning\":false,\"networks\":[";
  for (int i = 0; i < n; ++i) {
    if (i) json += ",";
    json += "{";
    json += "\"ssid\":\"" + WiFi.SSID(i) + "\",";
    json += "\"rssi\":" + String(WiFi.RSSI(i)) + ",";
    json += "\"encrypted\":" + String(WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? "false" : "true");
    json += "}";
  }
  json += "]}";

  WiFi.scanDelete();                    // naechster Aufruf startet neu
  request->send(200, "application/json", json);
}

// ======================= Fernbedienung: Webhandler =======================
// Alle Handler laufen im AsyncTCP-Task und dürfen nicht blockieren. Sie
// setzen deshalb nur Wünsche; die Arbeit macht TlpBle::loop().

void handleRemoteConfig(AsyncWebServerRequest *request) {
  String json = "{";
  json += "\"enabled\":" + String(TlpBle::isEnabled() ? "true" : "false") + ",";
  json += "\"mac\":\"" + TlpBle::addressString() + "\",";
  json += "\"type\":" + String(TlpBle::addressType()) + ",";
  json += "\"name\":\"" + TlpBle::remoteName() + "\",";
  json += "\"status\":\"" + TlpBle::statusText() + "\",";
  json += "\"connected\":" + String(TlpBle::isConnected() ? "true" : "false") + ",";
  json += "\"scanning\":" + String(TlpBle::scanBusy() ? "true" : "false") + ",";

  json += "\"lastButton\":\"";
  json += (TlpBle::lastButton() == TLP_NONE ? "" : tlpButtonName(TlpBle::lastButton()));
  json += "\",";
  json += "\"lastAge\":" + String(TlpBle::lastButtonAge() / 1000) + ",";
  json += "\"lastError\":\"" + remoteLastError + "\",";
  json += "\"lastNote\":\"" + remoteLastNote + "\",";

  json += "\"buttons\":[";
  for (int b = TLP_HOCH; b <= TLP_UNTEN_RECHTS; b++) {
    if (b > TLP_HOCH) json += ",";
    json += "{\"name\":\"" + String(tlpButtonName((TlpButton)b)) + "\",";
    json += "\"action\":" + String(TlpBle::mappingFor((TlpButton)b)) + "}";
  }
  json += "],";

  json += "\"actions\":[";
  for (size_t i = 0; i < remoteActionCount; i++) {
    if (i) json += ",";
    json += "{\"id\":" + String(i) + ",\"label\":\"" + String(remoteActions[i].label) + "\"}";
  }
  json += "]}";

  request->send(200, "application/json", json);
}

void handleRemoteSave(AsyncWebServerRequest *request) {
  bool    enabled  = request->hasParam("enabled", true) &&
                     request->getParam("enabled", true)->value() == "1";
  String  mac      = request->hasParam("mac", true)  ? request->getParam("mac", true)->value()  : TlpBle::addressString();
  String  name     = request->hasParam("name", true) ? request->getParam("name", true)->value() : TlpBle::remoteName();
  uint8_t addrType = request->hasParam("type", true)
                     ? (uint8_t)request->getParam("type", true)->value().toInt()
                     : TlpBle::addressType();

  // Belegung als Komma-Liste, Reihenfolge wie tlpButtonName(TLP_HOCH..).
  uint8_t mapping[TLP_BUTTON_COUNT];
  bool haveMapping = false;
  if (request->hasParam("map", true)) {
    String csv = request->getParam("map", true)->value();
    int idx = 0, from = 0;
    while (idx < TLP_BUTTON_COUNT && from <= csv.length()) {
      int comma = csv.indexOf(',', from);
      String part = (comma < 0) ? csv.substring(from) : csv.substring(from, comma);
      long v = part.toInt();
      mapping[idx++] = (v >= 0 && v < (long)remoteActionCount) ? (uint8_t)v : 0;
      if (comma < 0) break;
      from = comma + 1;
    }
    haveMapping = (idx == TLP_BUTTON_COUNT);
    if (!haveMapping) {
      request->send(400, "application/json",
                    "{\"status\":\"error\",\"message\":\"Tastenbelegung unvollständig\"}");
      return;
    }
  }

  TlpBle::applyConfig(enabled, mac, addrType, name, haveMapping ? mapping : nullptr);
  request->send(200, "application/json",
                "{\"status\":\"success\",\"message\":\"Fernbedienung gespeichert\"}");
}

void handleRemoteScan(AsyncWebServerRequest *request) {
  if (request->method() == HTTP_POST) {
    TlpBle::requestScan(6);
    request->send(200, "application/json", "{\"status\":\"success\",\"scanning\":true}");
    return;
  }
  String json = "{\"scanning\":" + String(TlpBle::scanBusy() ? "true" : "false") +
                ",\"devices\":" + TlpBle::scanResultsJson() + "}";
  request->send(200, "application/json", json);
}

void handleRemoteAction(AsyncWebServerRequest *request) {
  String what = request->hasParam("do", true) ? request->getParam("do", true)->value() : "";
  if      (what == "connect")    TlpBle::requestConnect();
  else if (what == "disconnect") TlpBle::requestDisconnect();
  else if (what == "forget")     TlpBle::requestForget();
  else {
    request->send(400, "application/json", "{\"status\":\"error\",\"message\":\"Unbekannte Aktion\"}");
    return;
  }
  request->send(200, "application/json", "{\"status\":\"success\"}");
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
    "name": "TrailLight Pro",
    "short_name": "TrailLight",
    "start_url": "/",
    "scope": "/",
    "display": "standalone",
    "orientation": "portrait",
    "theme_color": "#14161a",
    "background_color": "#14161a",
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
    EEPROM.write(SHUTOFF_ADDR, SHUTOFF_DEFAULT);
    EEPROM.write(MAGIC_ADDR, MAGIC_VALUE);
    EEPROM.commit();
  }

  Serial.println(F("\n\n==================================="));
  Serial.print(F("TrailLight Pro Firmware v"));
  Serial.println(FW_VERSION);
  Serial.print(F("Build: "));
  Serial.println(BUILD_DATE);
  Serial.println(F("==================================="));

  testDuration   = loadTestDuration();
  shutoffMinutes = loadShutoffMinutes();
  Serial.printf("Ruheabschaltung: %s\n",
                shutoffMinutes ? (String(shutoffMinutes) + " min").c_str() : "aus");

  // ADC vorbereiten
  analogReadResolution(12);

  // SPIFFS
  if (!SPIFFS.begin(true)) {
    Serial.println("SPIFFS Mount Failed");
  }

  // WLAN
  WiFi.setAutoReconnect(true);
  // persistent(false): die Zugangsdaten stehen in unserem EEPROM. Mit true
  // legt der ESP zusaetzlich eine eigene Kopie im NVS an und verbindet damit
  // beim Boot auf eigene Faust — eine zweite Wahrheit, die bei falschen
  // Daten ebenfalls endlos gegen das Netz laeuft und den AP stoert.
  WiFi.persistent(false);
  connectToWiFi();

  // Ausgänge
  setupPins();

  // Fernbedienung (BLE). Nach setupPins(), damit die erste Taste schalten kann.
  TlpBle::begin(onRemoteButton);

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
  server.on("/remote/config", HTTP_GET,  handleRemoteConfig);
  server.on("/remote/save",   HTTP_POST, handleRemoteSave);
  server.on("/remote/scan",   HTTP_GET,  handleRemoteScan);
  server.on("/remote/scan",   HTTP_POST, handleRemoteScan);
  server.on("/remote/action", HTTP_POST, handleRemoteAction);
  server.begin();

  // initiale LED-Szene wählen
  updateLedScene();
}

void loop() {
  // LED-Szene regelmäßig neu bestimmen
  updateLedScene();
  // Blinkmuster abspielen
  runLedPattern();

  // Fernbedienung: Reconnect und Tastendrücke abarbeiten
  TlpBle::loop();

  // Batterieschutz: nach Ruhezeit in den Tiefschlaf. Geprueft wird auch,
  // wenn nichts brennt — gerade der vergessene Leerlauf ist der teure Fall.
  static unsigned long lastShutoffCheck = 0;
  if (shutoffMinutes > 0 && millis() - lastShutoffCheck > 1000) {
    lastShutoffCheck = millis();
    if (millis() - lastSwitchActivity > (unsigned long)shutoffMinutes * 60000UL) {
      enterDeepSleep();    // kehrt nicht zurueck
    }
  }

  // Akku alle 30 Sekunden aktualisieren
  static unsigned long lastBatteryCheck = 0;
  if (millis() - lastBatteryCheck > 30000) {
    getBatteryStatus();
    lastBatteryCheck = millis();
  }
}
