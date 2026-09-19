#include <Arduino.h>
#include <WiFi.h>
#include <ESPAsyncWebServer.h>
#include <AsyncTCP.h>
#include <EEPROM.h>
#include "SPIFFS.h"
#include <ESPmDNS.h>
#include <esp_sleep.h>
#include <driver/gpio.h>
#include <Update.h>
#include <esp_ota_ops.h>
#include "tlp_eeprom.h"
#include "tlp_ble.h"
#include "web_assets.h"

// ======================= EEPROM-Konfiguration =======================
// Die Belegung steht vollstaendig in include/tlp_eeprom.h -- inklusive der
// Bereiche der Fernbedienung und der static_asserts, die Ueberlappungen
// beim Uebersetzen auffliegen lassen.
#define EEPROM_SIZE        TLP_EE_SIZE
#define SSID_ADDR          TLP_EE_SSID
#define PASS_ADDR          TLP_EE_PASS
#define TEST_DURATION_ADDR TLP_EE_TEST_DURATION
#define SHUTOFF_ADDR       TLP_EE_SHUTOFF
#define MAGIC_ADDR         TLP_EE_MAGIC
#define MAGIC_VALUE        TLP_EE_MAGIC_VALUE
#define MAX_TOTAL_POWER 60.0f
// So lange darf die WLAN-Verbindung im Betrieb weg sein, bevor der
// Access Point als Rückfallebene hochkommt.
#define WIFI_LOST_GRACE_MS 30000UL

#define DEVICE_HOSTNAME "TrailLightPro"

// ======================= Versionierung =======================
const char* FW_VERSION = "2026.09.0340";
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

// Teilerverhaeltnis der Spannungsmessung. Stand bisher doppelt: einmal in
// C++, einmal im JavaScript. Jetzt rechnet nur die Firmware und liefert die
// fertige Spannung mit.
// ACHTUNG: Der verbaute Teiler aus 47 k und 10 k hat rechnerisch 5,7, nicht
// 6 — die Anzeige liegt damit rund 5 % zu hoch. Welcher Wert richtig ist,
// haengt am tatsaechlich verbauten Akku; siehe docs/HARDWARE.md.
#define BATTERY_DIVIDER 6.0f

// Schwellen fuer den Akkuzustand. Ebenfalls nur hier: LED, Chipfarbe und
// CSS-Klasse lasen frueher drei verschiedene Groessen, sodass das Geraet
// gleichzeitig "Warnung" und "alles gut" melden konnte.
#define BATTERY_LOW_PCT       20
#define BATTERY_CRITICAL_PCT  10
float batteryPercent = 0;
float batteryVoltage = 0;

// ======================= Webserver =======================
AsyncWebServer server(80);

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

// ======================= Ausgabe absichern =======================
// Fremde Zeichenketten (SSID, Geraetename) landen in HTML-Attributen und in
// JSON. Ohne Maskierung bricht ein Anfuehrungszeichen aus dem Attribut aus
// bzw. macht die JSON-Antwort unlesbar — und der Browser verwirft dann die
// komplette Liste, nicht nur den einen Eintrag.

String htmlEscape(const String& in) {
  String out;
  out.reserve(in.length() + 16);
  for (unsigned int i = 0; i < in.length(); i++) {
    char c = in[i];
    switch (c) {
      case '&':  out += F("&amp;");  break;
      case '<':  out += F("&lt;");   break;
      case '>':  out += F("&gt;");   break;
      case '"':  out += F("&quot;"); break;
      case '\'': out += F("&#39;");  break;
      default:   out += c;
    }
  }
  return out;
}

String jsonEscape(const String& in) {
  String out;
  out.reserve(in.length() + 16);
  for (unsigned int i = 0; i < in.length(); i++) {
    char c = in[i];
    switch (c) {
      case '"':  out += F("\\\""); break;
      case '\\': out += F("\\\\"); break;
      case '\n': out += F("\\n");  break;
      case '\r': out += F("\\r");  break;
      case '\t': out += F("\\t");  break;
      default:
        if ((uint8_t)c < 0x20) {          // uebrige Steuerzeichen
          char buf[8];
          snprintf(buf, sizeof(buf), "\\u%04X", (uint8_t)c);
          out += buf;
        } else {
          out += c;                        // UTF-8 darf roh durch
        }
    }
  }
  return out;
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
// Der Mutex schuetzt Lesen, Rechnen und Schreiben als ein Stueck.
// applyStateMask() wird aus dem AsyncTCP-Task (Prioritaet 10) und aus
// loop() (Prioritaet 1) auf demselben Kern gerufen. Wurde die Schreib-
// schleife verdraengt, entstand eine Mischmaske, die als Ganzes nie gegen
// MAX_TOTAL_POWER geprueft war -- konstruierbar sind 84 W bei erlaubten 60.
portMUX_TYPE outputMux = portMUX_INITIALIZER_UNLOCKED;

bool applyStateMask(uint8_t target, float* powerOut = nullptr,
                    uint8_t protect = 0, uint8_t* shedOut = nullptr) {
  uint8_t shed = 0;
  unsigned long now = millis();

  portENTER_CRITICAL(&outputMux);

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
  if (total > MAX_TOTAL_POWER) {
    portEXIT_CRITICAL(&outputMux);
    return false;
  }

  for (size_t i = 0; i < pinCount; i++) setOutput(i, (target & (1 << i)) != 0);
  // Jeder Schaltvorgang schiebt die Ruheabschaltung nach hinten.
  lastSwitchActivity = millis();
  portEXIT_CRITICAL(&outputMux);
  return true;
}

// ======================= Fernbedienung: Aktionstabelle =======================
// Die IDs stehen im EEPROM und im Webinterface — bestehende Einträge nicht
// umnummerieren, nur hinten anhängen.
enum ActionKind : uint8_t { AK_NONE = 0, AK_TOGGLE, AK_ON, AK_OFF };

// Die Positionen in outputPins[] haben Namen. Das ist die einzige Stelle,
// die die Reihenfolge kennt -- frueher kodierten sieben Defines sie ein
// zweites Mal, und wer eine Leuchte einfuegte, musste beide von Hand im
// Gleichtakt halten, ohne dass der Compiler etwas gemerkt haette.
enum LampIndex : uint8_t {
  L_SCHLUSS_L = 0, L_SCHLUSS_R, L_BLINK_L, L_BLINK_R,
  L_BREMSE, L_NEBEL, L_RUECK, LAMP_COUNT
};
static_assert(LAMP_COUNT == sizeof(outputPins) / sizeof(OutputPin),
              "LampIndex und outputPins[] sind auseinandergelaufen");

// Maske aus Indizes, statt sie von Hand hinzuschreiben.
static constexpr uint8_t lampMask(uint8_t i) { return (uint8_t)(1u << i); }
#define M_ALLE ((uint8_t)((1u << LAMP_COUNT) - 1u))

struct RemoteAction {
  const char* label;   // nullptr = Name kommt aus outputPins[lamp]
  ActionKind  kind;
  int8_t      lamp;    // Index in outputPins, -1 = Gruppe (dann zaehlt mask)
  uint8_t     mask;    // nur bei lamp == -1
};

// ACHTUNG: Die IDs (Kommentarnummern) stehen im EEPROM und im Webinterface.
// Bestehende Eintraege nicht umnummerieren, nur hinten anhaengen.
const RemoteAction remoteActions[] = {
  /*  0 */ { "— keine Funktion",          AK_NONE,   -1, 0 },
  /*  1 */ { nullptr,                     AK_TOGGLE, L_SCHLUSS_L, 0 },
  /*  2 */ { nullptr,                     AK_TOGGLE, L_SCHLUSS_R, 0 },
  /*  3 */ { nullptr,                     AK_TOGGLE, L_BLINK_L,   0 },
  /*  4 */ { nullptr,                     AK_TOGGLE, L_BLINK_R,   0 },
  /*  5 */ { nullptr,                     AK_TOGGLE, L_BREMSE,    0 },
  /*  6 */ { nullptr,                     AK_TOGGLE, L_NEBEL,     0 },
  /*  7 */ { nullptr,                     AK_TOGGLE, L_RUECK,     0 },
  /*  8 */ { "Schlusslichter umschalten", AK_TOGGLE, -1, lampMask(L_SCHLUSS_L) | lampMask(L_SCHLUSS_R) },
  /*  9 */ { "Schlusslichter ein",        AK_ON,     -1, lampMask(L_SCHLUSS_L) | lampMask(L_SCHLUSS_R) },
  /* 10 */ { "Schlusslichter aus",        AK_OFF,    -1, lampMask(L_SCHLUSS_L) | lampMask(L_SCHLUSS_R) },
  /* 11 */ { "Warnblinker",               AK_TOGGLE, -1, lampMask(L_BLINK_L)   | lampMask(L_BLINK_R)   },
  /* 12 */ { "Alles aus",                 AK_OFF,    -1, M_ALLE },
};
const size_t remoteActionCount = sizeof(remoteActions) / sizeof(RemoteAction);

// Beschriftung und Maske einer Aktion. Bei Einzelleuchten stammt beides aus
// outputPins[] -- damit gibt es keine zweite Namensliste mehr, die beim
// Umbenennen vergessen werden koennte.
const char* actionLabel(size_t id) {
  const RemoteAction& a = remoteActions[id];
  return a.label ? a.label : outputPins[a.lamp].name;
}

uint8_t actionMask(size_t id) {
  const RemoteAction& a = remoteActions[id];
  return a.lamp >= 0 ? lampMask((uint8_t)a.lamp) : a.mask;
}

// ======================= Statusdefinitionen =======================
enum SystemStatus {
  STATUS_BOOTING,
  STATUS_WIFI_CONNECTED,
  STATUS_AP_MODE,
  STATUS_ERROR
};

SystemStatus currentStatus = STATUS_BOOTING;

// Frueher lief daneben ein `bool isAPMode`, das an vier Stellen von Hand im
// Gleichtakt gehalten wurde. Es war immer exakt dieser Vergleich.
inline bool isAPMode() { return currentStatus == STATUS_AP_MODE; }

// Ließ sich das Dateisystem einbinden? Ohne es fehlen CSS und JavaScript,
// die Oberfläche ist dann tot — das bleibt dauerhaft ein Fehlerzustand.
bool spiffsOk = true;

// Neustart wird im Webhandler nur angemeldet und in loop() ausgeführt —
// dort darf blockiert werden, und die Antwort ist bis dahin draußen.
bool          restartRequested   = false;
unsigned long restartRequestedAt = 0;

// ======================= Firmware-Aktualisierung =======================
// Laeuft ein Upload gerade? Das Flag hat zwei Aufgaben: es haelt die
// Ruheabschaltung zurueck -- ein Tiefschlaf mitten im Schreiben hinterliesse
// ein halbes Image -- und es weist einen zweiten gleichzeitigen Upload ab.
volatile bool otaActive = false;
// Fehlertext des letzten Versuchs, damit die Oberflaeche etwas Besseres
// zeigen kann als "fehlgeschlagen".
char otaError[96] = {0};

// Seit wann ist die WLAN-Verbindung im Betrieb weg? 0 = sie steht.
unsigned long staLostSince = 0;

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
  // Höchste Priorität zuerst.
  // spiffsOk wird direkt geprüft, nicht über currentStatus: connectToWiFi()
  // setzt den Status danach ohnehin auf AP- oder WLAN-Betrieb und würde einen
  // dort gesetzten STATUS_ERROR wieder überschreiben.
  if (!spiffsOk) {
    selectPattern(&PAT_ERROR);
  } else if (currentStatus == STATUS_ERROR) {
    selectPattern(&PAT_ERROR);
  } else if (batteryPercent < BATTERY_CRITICAL_PCT) {
    selectPattern(&PAT_CRIT_BATT);
  } else if (batteryPercent < BATTERY_LOW_PCT) {
    selectPattern(&PAT_LOW_BATT);
  // AP-Modus zuerst: dort ist der Stationsstatus immer WL_DISCONNECTED,
  // sonst gewinnt unten immer das "Verbinde"-Muster und PAT_AP_MODE waere
  // nie zu sehen.
  } else if (isAPMode()) {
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
// ======================= EEPROM: Rueckgabewerte auswerten =======================
// Der EEPROM liegt auf NVS. begin() scheitert bei vollem NVS -- dort legt
// auch das BLE-Bonding ab -- und commit() kann ebenfalls fehlschlagen.
// Vorher wurde beides ignoriert: handleSettings meldete "gespeichert",
// startete neu, und das Geraet las die alten Daten.

bool saveTestDuration(unsigned int duration) {
  if (!EEPROM.begin(EEPROM_SIZE)) return false;
  EEPROM.write(TEST_DURATION_ADDR, duration);
  bool ok = EEPROM.commit();
  EEPROM.end();
  return ok;
}

unsigned int loadTestDuration() {
  if (!EEPROM.begin(EEPROM_SIZE)) return 3;
  unsigned int duration = EEPROM.read(TEST_DURATION_ADDR);
  EEPROM.end();
  if (duration < 1 || duration > 10) duration = 3;
  return duration;
}

bool saveShutoffMinutes(unsigned int minutes) {
  if (!EEPROM.begin(EEPROM_SIZE)) return false;
  EEPROM.write(SHUTOFF_ADDR, (uint8_t)minutes);
  bool ok = EEPROM.commit();
  EEPROM.end();
  return ok;
}

unsigned int loadShutoffMinutes() {
  // Scheitert begin(), liefert read() 0 -- das hiesse "keine Abschaltung".
  // Genau deshalb wird hier der Vorgabewert zurueckgegeben und nicht 0.
  if (!EEPROM.begin(EEPROM_SIZE)) return SHUTOFF_DEFAULT;
  uint8_t v = EEPROM.read(SHUTOFF_ADDR);
  EEPROM.end();
  // 0xFF = nie beschrieben (Geraete aus der Zeit vor dieser Funktion).
  // 0 ist eine gueltige Wahl und heisst "keine Abschaltung".
  if (v == 0xFF || v > SHUTOFF_MAX) return SHUTOFF_DEFAULT;
  return v;
}

bool saveWiFiCredentials(const String &ssid, const String &password) {
  if (!EEPROM.begin(EEPROM_SIZE)) return false;
  for (int i = 0; i < 32; ++i) EEPROM.write(SSID_ADDR + i, i < (int)ssid.length() ? ssid[i] : 0);
  for (int i = 0; i < 64; ++i) EEPROM.write(PASS_ADDR + i, i < (int)password.length() ? password[i] : 0);
  bool ok = EEPROM.commit();
  EEPROM.end();
  return ok;
}

void loadWiFiCredentials() {
  static bool loaded = false;
  if (loaded) return;

  EEPROM.begin(EEPROM_SIZE);

  saved_ssid = "";
  for (int i = 0; i < 32; ++i) {
    uint8_t b = EEPROM.read(SSID_ADDR + i);
    if (b == 0x00 || b == 0xFF) break;   // 0xFF kommt in UTF-8 nie vor
    saved_ssid += char(b);               // Umlaute sind Mehrbyte-UTF-8
  }

  saved_password = "";
  for (int i = 0; i < 64; ++i) {
    uint8_t b = EEPROM.read(PASS_ADDR + i);
    if (b == 0x00 || b == 0xFF) break;
    saved_password += char(b);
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
// Feste Puffer statt String: gelesen werden sie im AsyncTCP-Task, neu
// gesetzt im loop()-Task. String::operator= gibt den alten Heap-Puffer frei
// -- eine Verdraengung zwischen free() und Zuweisung liess den Webserver
// ueber einen baumelnden Zeiger lesen. Der portMUX haelt zusaetzlich die
// Kopie zusammen; ein abgeschnittener Text ist unschoen, ein halber
// Zeiger nicht.
#define REMOTE_MSG_LEN 96
char remoteLastError[REMOTE_MSG_LEN] = "";
// Letzter Lastabwurf — Hinweis, keine Fehlermeldung.
char remoteLastNote[REMOTE_MSG_LEN] = "";
portMUX_TYPE remoteMsgMux = portMUX_INITIALIZER_UNLOCKED;

// Setzen und Lesen laufen immer ueber diese beiden.
void setRemoteMsg(char* ziel, const String& text) {
  portENTER_CRITICAL(&remoteMsgMux);
  strncpy(ziel, text.c_str(), REMOTE_MSG_LEN - 1);
  ziel[REMOTE_MSG_LEN - 1] = 0;
  portEXIT_CRITICAL(&remoteMsgMux);
}

String getRemoteMsg(const char* quelle) {
  char kopie[REMOTE_MSG_LEN];
  portENTER_CRITICAL(&remoteMsgMux);
  memcpy(kopie, quelle, REMOTE_MSG_LEN);
  portEXIT_CRITICAL(&remoteMsgMux);
  kopie[REMOTE_MSG_LEN - 1] = 0;
  return String(kopie);
}

// Wird aus TlpBle::loop() gerufen, also aus dem Arduino-loop() — nicht aus
// dem BLE-Host-Task. Hier darf gearbeitet werden.
void onRemoteButton(TlpButton button, uint8_t actionId) {
  if (actionId == 0 || actionId >= remoteActionCount) return;
  const RemoteAction& a = remoteActions[actionId];
  const uint8_t  mask  = actionMask(actionId);
  const char*    label = actionLabel(actionId);

  uint8_t before = currentStateMask();
  uint8_t target = before;

  switch (a.kind) {
    case AK_ON:     target |=  mask; break;
    case AK_OFF:    target &= ~mask; break;
    case AK_TOGGLE:
      // Gruppe: irgendetwas an -> alles aus, sonst alles an.
      if (before & mask) target &= ~mask;
      else               target |=  mask;
      break;
    default: return;
  }

  // Auch ein wirkungsloser Druck ist Bedienung: "Alles aus" auf bereits
  // dunklem Geraet darf die Ruheabschaltung nicht ins Leere laufen lassen.
  // Frueher wurde lastSwitchActivity nur in applyStateMask() gesetzt, also
  // genau dann nicht, wenn sich nichts aenderte — der Pruefer bediente, und
  // das Geraet schlief trotzdem ein.
  lastSwitchActivity = millis();
  if (target == before) return;

  float   power = 0;
  uint8_t shed  = 0;
  // Geschützt ist, was dieser Tastendruck gerade einschaltet.
  uint8_t protect = (uint8_t)(target & ~before);

  if (!applyStateMask(target, &power, protect, &shed)) {
    setRemoteMsg(remoteLastError, String(label) + ": Leistungsgrenze überschritten ("
                 + String(power, 0) + " W von max. " + String(MAX_TOTAL_POWER, 0) + " W)");
    setRemoteMsg(remoteLastNote, "");
    Serial.printf("[FB] %s -> %s abgelehnt, %.0f W > %.0f W\n",
                  TlpBle::buttonName(button), label, power, MAX_TOTAL_POWER);
    return;
  }

  setRemoteMsg(remoteLastError, "");
  if (shed) {
    setRemoteMsg(remoteLastNote, namesForMask(shed) + " abgeschaltet (Leistungsgrenze)");
    Serial.printf("[FB] %s -> %s (%.0f W), abgeworfen: %s\n",
                  TlpBle::buttonName(button), label, power, namesForMask(shed).c_str());
  } else {
    setRemoteMsg(remoteLastNote, "");
    Serial.printf("[FB] %s -> %s (%.0f W)\n",
                  TlpBle::buttonName(button), label, power);
  }
}

// Der eine Akkuzustand, den Firmware und Oberflaeche gemeinsam benutzen.
const char* batteryState() {
  if (batteryPercent < BATTERY_CRITICAL_PCT) return "critical";
  if (batteryPercent < BATTERY_LOW_PCT)      return "low";
  return "ok";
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
// Die Seite liegt derzeit bei rund 10,6 KB. Einmal vorab Platz holen, statt
// ihn ueber rund 90 Verkettungen Stueck fuer Stueck nachzufordern: das
// spart ebenso viele realloc-Aufrufe und damit Fragmentierung.
//
// ACHTUNG: Der Wert MUSS ueber der tatsaechlichen Seitengroesse bleiben.
// Als die Reiter dazukamen, wuchs die Seite von 9.340 auf 10.594 Byte und
// lief damit ueber die damaligen 10240 hinaus -- messbar sofort: zehn
// gleichzeitige Abrufe lieferten wieder zwei 503 statt zehn 200.
// Nachmessen mit:  curl -s -o /dev/null -w '%{size_download}' http://.../
// Vor allem aber wird ein Fehlschlag sichtbar -- String::operator+= wirft
// den Rueckgabewert von concat() weg, eine gescheiterte Vergroesserung
// blieb also unbemerkt und der Browser bekam HTTP 200 mit abgeschnittener
// Seite. Reicht der Speicher nicht, liefert generatePage() jetzt einen
// leeren String, und handleRoot antwortet ehrlich mit 503.
#define PAGE_RESERVE 12288

String generatePage() {
  unsigned long uptime = millis() / 1000;

  String html;
  if (!html.reserve(PAGE_RESERVE)) {
    Serial.println(F("[WEB] Kein Speicher fuer die Seite"));
    return String();
  }

  html += R"rawliteral(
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
<!-- Faengt Klicks neben offenen Dialogen ab. Ohne das ging ein Tipp
     durch und konnte bei gescrollter Seite einen Leuchten-Knopf treffen. -->
<div id="modalBackdrop"></div>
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
    <button class="close-btn" onclick="hideModal('wifiModal')">&times;</button>
  </div>
  <div class="modal-content">
    <button class="mdc-button" onclick="scanWifiNetworks()" style="margin-bottom: 20px;">
      <span class="mdc-button__label">Netzwerke neu scannen</span>
    </button>
    <div id="wifiList" style="width: 100%; max-height: 300px; overflow-y: auto;"></div>
  </div>
</div>
<div id="settingsModal" class="modal">
 <div class="modal-frame">
  <div class="modal-header">
    <h3 style="color: var(--accent);">Einstellungen</h3>
    <button class="close-btn" onclick="closeModal()">&times;</button>
  </div>
  <div class="modal-fixedtop">
    <div style="display: flex; justify-content: center; gap: 16px; margin-bottom: 18px; flex-wrap: wrap;">
      <div class="mdc-chip" style="background-color: )rawliteral";
  html += (isAPMode() ? "var(--warn-bg)" : "var(--ok-bg)");
  html += R"rawliteral(;"><div class="mdc-chip__icon mdc-chip__icon--leading" style="color: )rawliteral";
  html += (isAPMode() ? "var(--warn)" : "var(--ok)");
  // AP und Station teilen sich dasselbe Symbol; unterschieden wird ueber
  // die Farbe und den Text daneben.
  html += R"rawliteral(;"><svg class="ic"><use href="#i-wifi"/></svg></div><div class="mdc-chip__text">)rawliteral";
  html += (isAPMode() ? String("AP-Modus") : "WLAN: " + htmlEscape(saved_ssid));
  html += R"rawliteral(</div></div>
      <div class="mdc-chip battery-chip" style="background-color: var(--ok-bg);">
        <div class="mdc-chip__icon mdc-chip__icon--leading" style="color: var(--ok);">
          <svg class="ic"><use href="#i-bat"/></svg>
        </div>
        <div class="mdc-chip__text">)rawliteral";
  // War ein JS-Template-Literal in einem C++-Rohstring: der Text
  // "${String((batteryVoltage * 6), 2)}V" stand woertlich auf der Seite,
  // bis das JavaScript ihn ueberschrieben hat.
  html += String(batteryVoltage * BATTERY_DIVIDER, 2) + "V";
  html += R"rawliteral(</div>
      </div>
    </div>
    <!-- Reiter. Die Felder der ausgeblendeten Bereiche bleiben im DOM:
         saveAllSettings() liest Testdauer, Ruhezeit, SSID und Passwort in
         einem Rutsch, egal welcher Reiter gerade offen ist. -->
    <nav class="tabs" role="tablist">
      <button class="tab" role="tab" aria-selected="true"
              onclick="showTab('geraet')" id="tabbtn-geraet">Gerät</button>
      <button class="tab" role="tab" aria-selected="false"
              onclick="showTab('netz')" id="tabbtn-netz">Verbindung</button>
      <button class="tab" role="tab" aria-selected="false"
              onclick="showTab('fb')" id="tabbtn-fb">Fernbedienung</button>
      <button class="tab" role="tab" aria-selected="false"
              onclick="showTab('fw')" id="tabbtn-fw">Update</button>
    </nav>
  </div>

  <div class="modal-content" id="settingsScroll">
    <section class="tab-panel" id="tab-geraet" role="tabpanel">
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
    </section>

    <section class="tab-panel" id="tab-netz" role="tabpanel" hidden>
      <button class="mdc-button" onclick="scanWifiNetworks()">
        <span class="mdc-button__label">WiFi-Netzwerke suchen</span>
      </button>
      <div class="input-container">
        <div class="mdc-text-field">
          <label class="mdc-text-field__label">WiFi SSID</label>
          <input type="text" id="wifiSsid" class="mdc-text-field__input" value=")rawliteral";
  html += htmlEscape(saved_ssid);
  html += R"rawliteral(" style="text-align: center;">
        </div>
      </div>
      <div class="input-container">
        <div class="mdc-text-field">
          <label class="mdc-text-field__label">WiFi Passwort</label>
          <input type="password" id="wifiPassword" class="mdc-text-field__input" value=")rawliteral";
  html += htmlEscape(saved_password);
  html += R"rawliteral(" style="text-align: center;">
        </div>
      </div>
    </section>

    <!-- Fernbedienung: Inhalt baut script.js aus /remote/config -->
    <section class="tab-panel" id="tab-fb" role="tabpanel" hidden>
      <div id="remoteSection"></div>
    </section>

    <!-- Firmware: Inhalt baut script.js aus /update/info -->
    <section class="tab-panel" id="tab-fw" role="tabpanel" hidden>
      <div id="updateSection"></div>
    </section>
  </div>

  <!-- Eine Fusszeile fuer alle Reiter: der Knopf steht immer an derselben
       Stelle, showTab() setzt Beschriftung und Wirkung. -->
  <div class="modal-footer">
    <button class="mdc-button primary" id="tabAction" onclick="tabAction()">
      <span class="mdc-button__label" id="tabActionLabel">Einstellungen speichern</span>
    </button>
  </div>
 </div>
</div>
<div id="bleModal" class="modal">
  <div class="modal-header">
    <h3 style="color: var(--accent);">Fernbedienung suchen</h3>
    <button class="close-btn" onclick="hideModal('bleModal')">&times;</button>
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
  // `volts` ist die fertig hochgerechnete Akkuspannung, `state` der eine
  // Zustand, den auch die LED benutzt. Die Oberfläche rechnet und
  // entscheidet damit nichts mehr selbst.
  json += "\"volts\":" + String(batteryVoltage * BATTERY_DIVIDER, 2) + ",";
  json += "\"state\":\"" + String(batteryState()) + "\",";
  json += "\"mode\":\"" + String(isAPMode() ? "ap" : "wifi") + "\"";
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

  // Klemmen wie beim Shutoff darunter. Ohne das ergibt duration=-1 nach der
  // Zuweisung an unsigned int 4294967295 — der Testlauf endete nie und liess
  // eine Leuchte an.
  long rawDuration = request->getParam("duration", true)->value().toInt();
  if (rawDuration < 1)  rawDuration = 1;
  if (rawDuration > 10) rawDuration = 10;
  int newDuration = (int)rawDuration;
  String newSSID = request->getParam("ssid", true)->value();
  String newPassword = request->getParam("password", true)->value();

  bool ok = true;

  testDuration = newDuration;
  ok = saveTestDuration(testDuration) && ok;

  // Optional, damit ein aelterer Client den Wert nicht ungewollt loescht.
  if (request->hasParam("shutoff", true)) {
    long v = request->getParam("shutoff", true)->value().toInt();
    if (v < 0) v = 0;
    if (v > SHUTOFF_MAX) v = SHUTOFF_MAX;
    shutoffMinutes = (unsigned int)v;
    ok = saveShutoffMinutes(shutoffMinutes) && ok;
    lastSwitchActivity = millis();     // neue Frist ab jetzt
    Serial.printf("Ruheabschaltung: %s\n",
                  shutoffMinutes ? (String(shutoffMinutes) + " min").c_str() : "aus");
  }

  bool wifiChanged = (newSSID != saved_ssid) || (newPassword != saved_password);
  ok = saveWiFiCredentials(newSSID, newPassword) && ok;

  // Schreiben fehlgeschlagen? Dann NICHT neu starten -- das Geraet laese
  // sonst die alten Daten und der Nutzer haette "gespeichert" gelesen.
  if (!ok) {
    Serial.println(F("EEPROM: Schreiben fehlgeschlagen"));
    request->send(500, "application/json",
                  "{\"status\":\"error\",\"restart\":false,"
                  "\"message\":\"Speichern fehlgeschlagen - Einstellungen unveraendert\"}");
    return;
  }

  if (wifiChanged) {
    request->send(200, "application/json",
                  "{\"status\":\"success\",\"restart\":true,"
                  "\"message\":\"Einstellungen gespeichert! Neustart wegen WiFi-Aenderung...\"}");
    // Neustart NUR anmelden. Frueher lief hier blinkRestartPattern() mit
    // 1600 ms delay() und danach ESP.restart() -- mitten im AsyncTCP-Task,
    // bevor die gerade abgesetzte Antwort den Socket verlassen hatte. Der
    // Nutzer sah "Failed to fetch", obwohl korrekt gespeichert wurde, und
    // speicherte ein zweites Mal. Ausgefuehrt wird der Neustart in loop().
    restartRequested = true;
    restartRequestedAt = millis();
  } else {
    request->send(200, "application/json",
                  "{\"status\":\"success\",\"restart\":false,"
                  "\"message\":\"Einstellungen gespeichert\"}");
  }
}

// Der Scan darf den AP nicht abschalten: das Handy haengt daran, die Antwort
// kaeme sonst nie an. Und er darf nicht blockieren — dieser Handler laeuft im
// AsyncTCP-Task. Also asynchron scannen und den Fortschritt abfragen lassen.
// Merkt den WLAN-Modus ueber einen Scan hinweg (Befund 10).
static wifi_mode_t modeBeforeScan      = WIFI_AP;
static bool        restoreModeAfterScan = false;

void handleScanWifi(AsyncWebServerRequest *request) {
  int n = WiFi.scanComplete();

  if (n == WIFI_SCAN_RUNNING) {
    request->send(200, "application/json", "{\"scanning\":true,\"networks\":[]}");
    return;
  }

  if (n == WIFI_SCAN_FAILED) {          // noch keiner gelaufen -> starten
    // Zum Scannen muss die Station aktiv sein; der AP bleibt dabei stehen.
    // Der vorherige Modus wird gemerkt und nach dem Scan wiederhergestellt:
    // connectToWiFi() schaltet die Station bei fehlgeschlagener Anmeldung
    // bewusst ab, weil AP und Station eine Antenne teilen. Ohne das
    // Zurücksetzen wäre dieser Schutz nach dem ersten Scan bis zum Neustart
    // verloren — der AP verlöre Beacons, und das Handy flöge womöglich
    // mitten im Speichern aus dem Netz.
    if (WiFi.getMode() == WIFI_AP) {
      modeBeforeScan  = WIFI_AP;
      restoreModeAfterScan = true;
      WiFi.mode(WIFI_AP_STA);
    }
    WiFi.scanNetworks(true);            // true = asynchron
    request->send(200, "application/json", "{\"scanning\":true,\"networks\":[]}");
    return;
  }

  String json = "{\"scanning\":false,\"networks\":[";
  for (int i = 0; i < n; ++i) {
    if (i) json += ",";
    json += "{";
    json += "\"ssid\":\"" + jsonEscape(WiFi.SSID(i)) + "\",";
    json += "\"rssi\":" + String(WiFi.RSSI(i)) + ",";
    json += "\"encrypted\":" + String(WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? "false" : "true");
    json += "}";
  }
  json += "]}";

  WiFi.scanDelete();                    // naechster Aufruf startet neu

  // Station wieder abschalten, falls sie nur fuer den Scan an war.
  if (restoreModeAfterScan) {
    restoreModeAfterScan = false;
    WiFi.mode(modeBeforeScan);
  }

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
  // Bauart der gekoppelten Fernbedienung. Sie entscheidet ueber die
  // Tastennamen unten und steht deshalb auch in der Oberflaeche.
  json += "\"kind\":\"" + jsonEscape(TlpBle::kindName()) + "\",";
  json += "\"status\":\"" + TlpBle::statusText() + "\",";
  json += "\"connected\":" + String(TlpBle::isConnected() ? "true" : "false") + ",";
  json += "\"scanning\":" + String(TlpBle::scanBusy() ? "true" : "false") + ",";

  json += "\"lastButton\":\"";
  json += (TlpBle::lastButton() == TLP_NONE ? "" : TlpBle::buttonName(TlpBle::lastButton()));
  json += "\",";
  json += "\"lastAge\":" + String(TlpBle::lastButtonAge() / 1000) + ",";
  json += "\"lastError\":\"" + jsonEscape(getRemoteMsg(remoteLastError)) + "\",";
  json += "\"lastNote\":\"" + jsonEscape(getRemoteMsg(remoteLastNote)) + "\",";

  json += "\"buttons\":[";
  for (int b = TLP_HOCH; b <= TLP_UNTEN_RECHTS; b++) {
    if (b > TLP_HOCH) json += ",";
    json += "{\"name\":\"" + String(TlpBle::buttonName((TlpButton)b)) + "\",";
    json += "\"action\":" + String(TlpBle::mappingFor((TlpButton)b)) + "}";
  }
  json += "],";

  json += "\"actions\":[";
  for (size_t i = 0; i < remoteActionCount; i++) {
    if (i) json += ",";
    json += "{\"id\":" + String(i) + ",\"label\":\"" + jsonEscape(actionLabel(i)) + "\"}";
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

  // Belegung als Komma-Liste, Reihenfolge wie TlpBle::buttonName(TLP_HOCH..).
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

  bool macOk = TlpBle::applyConfig(enabled, mac, addrType, name,
                                   haveMapping ? mapping : nullptr);
  // Ungültige Adresse: Belegung und Aktiv-Flag sind übernommen, das
  // eingetragene Gerät bleibt aber unverändert. Das muss der Nutzer
  // erfahren — vorher meldete der Handler auch dann "gespeichert".
  if (!macOk) {
    request->send(400, "application/json",
                  "{\"status\":\"error\",\"message\":\"Ungültige Geräteadresse - "
                  "Belegung gespeichert, Gerät unverändert\"}");
    return;
  }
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

// ======================= Firmware-Aktualisierung: Webhandler ===========
// Der Weg ist bewusst der gleiche wie bei der CCU3: die fertige
// `firmware.bin` wird vom Rechner oder Handy geholt und hier hochgeladen.
// Das Gerät lädt sie NICHT selbst — dafür bräuchte es TLS mit Wurzel-
// zertifikaten im Flash, und die laufen irgendwann ab.

// Wann kam der letzte Datenblock? Bricht der Browser mitten im Upload weg,
// kommt kein abschließender Aufruf mehr — ohne diese Uhr bliebe otaActive
// für immer stehen und mit ihm die Ruheabschaltung.
// volatile: wird im AsyncTCP-Task geschrieben und in loop() gelesen.
volatile unsigned long otaLastChunk = 0;
#define OTA_STALL_MS 30000

// Gibt es überhaupt einen zweiten App-Slot? Mit huge_app.csv gab es keinen.
// Die Oberfläche soll das sagen können, bevor jemand 1,3 MB überträgt.
bool otaPossible() {
  return esp_ota_get_next_update_partition(NULL) != NULL;
}

void handleUpdateInfo(AsyncWebServerRequest *request) {
  const esp_partition_t* next = esp_ota_get_next_update_partition(NULL);
  String json = "{\"version\":\"";
  json += jsonEscape(FW_VERSION);
  json += "\",\"build\":\"";
  json += jsonEscape(BUILD_DATE);
  json += "\",\"sketch\":";
  json += String(ESP.getSketchSize());
  json += ",\"slot\":";
  json += String(next ? (uint32_t)next->size : 0);
  json += ",\"possible\":";
  json += (next ? "true" : "false");
  json += ",\"busy\":";
  json += (otaActive ? "true" : "false");
  // Im AP-Modus gibt es kein Internet. Ohne diese Angabe liefe der
  // Versionsabgleich der Oberflaeche erst in einen Timeout, bevor er
  // aufgibt -- mit ihr sagt sie es sofort.
  json += ",\"apMode\":";
  json += (isAPMode() ? "true" : "false");
  json += ",\"error\":\"";
  json += jsonEscape(otaError);
  json += "\"}";
  request->send(200, "application/json", json);
}

static void otaFail(const char* grund) {
  strncpy(otaError, grund, sizeof(otaError) - 1);
  otaError[sizeof(otaError) - 1] = 0;
  Serial.printf("[OTA] abgebrochen: %s\n", otaError);
  if (Update.isRunning()) Update.abort();
  otaActive = false;
}

// Läuft im AsyncTCP-Task und schreibt dabei Flash. Das ist die eine bewusste
// Ausnahme von der Regel "Webhandler blockieren nie": während einer
// Aktualisierung hat das Gerät nichts Wichtigeres zu tun, und der Umweg über
// loop() hieße, 1,3 MB zwischenzupuffern — dafür gibt es keinen Speicher.
void handleUpdateUpload(AsyncWebServerRequest *request, const String& filename,
                        size_t index, uint8_t *data, size_t len, bool final) {
  if (index == 0) {
    otaError[0] = 0;

    if (otaActive) {
      otaFail("Es läuft bereits eine Aktualisierung");
      return;
    }
    if (!otaPossible()) {
      otaFail("Kein zweiter App-Slot — Partitionstabelle ohne OTA");
      return;
    }
    // Erstes Byte eines ESP32-Images ist immer 0xE9. Das erkennt keine
    // falsche Firmware, aber jede Datei, die gar keine ist — etwa wenn
    // jemand versehentlich die spiffs.bin oder ein ZIP auswählt.
    if (len < 1 || data[0] != 0xE9) {
      otaFail("Das ist kein ESP32-Image (Kennbyte 0xE9 fehlt)");
      return;
    }

    // Keine Lampe soll über den Neustart hinweg brennen, und während des
    // Schreibens hat der Akku Besseres zu tun.
    applyStateMask(0);

    // Reihenfolge ist wichtig: Die Uhr muss stehen, BEVOR otaActive gesetzt
    // wird. Sonst sieht loop() einen laufenden Upload mit einem Zeitstempel
    // aus einem früheren Versuch, und der Wächter unten schlägt sofort zu —
    // unabhängig davon, wie groß OTA_STALL_MS ist.
    otaLastChunk = millis();
    otaActive    = true;
    Serial.printf("[OTA] Start: %s\n", filename.c_str());

    // Die Größe MUSS mit: mit UPDATE_SIZE_UNKNOWN löscht esp_ota_begin()
    // die ganze Partition im Voraus — bei 1,875 MB dauert das länger als
    // OTA_STALL_MS, und weil währenddessen kein Datenblock ankommt, hat der
    // Wächter weiter unten die eigene Übertragung abgeschossen.
    // contentLength ist die Bruttogröße samt Multipart-Rahmen, also ein
    // paar hundert Byte zu groß; gelöscht wird ohnehin sektorweise.
    size_t erwartet = request->contentLength();
    if (!Update.begin(erwartet ? erwartet : UPDATE_SIZE_UNKNOWN)) {
      otaFail(Update.errorString());
      return;
    }

    // Nach dem Löschen noch einmal stellen: das Erase zählt nicht als
    // Stillstand, es ist Arbeit.
    otaLastChunk = millis();
  }

  if (!otaActive) return;          // nach einem Fehler den Rest verwerfen
  otaLastChunk = millis();

  if (len && Update.write(data, len) != len) {
    otaFail(Update.errorString());
    return;
  }

  if (final) {
    if (!Update.end(true)) {
      otaFail(Update.errorString());
      return;
    }
    otaActive = false;
    Serial.printf("[OTA] fertig, %u Byte geschrieben\n",
                  (unsigned)(index + len));
  }
}

// Antwort und Neustart. Der Neustart geht über dasselbe Flag wie nach einer
// WLAN-Änderung: loop() wirft vorher die Ausgänge ab und lässt der Antwort
// Zeit, den Socket zu verlassen.
void handleUpdateDone(AsyncWebServerRequest *request) {
  if (otaError[0]) {
    request->send(400, "application/json",
                  String("{\"ok\":false,\"error\":\"") + jsonEscape(otaError) + "\"}");
    return;
  }
  if (!Update.isFinished()) {
    request->send(400, "application/json",
                  "{\"ok\":false,\"error\":\"Übertragung unvollständig\"}");
    return;
  }
  request->send(200, "application/json", "{\"ok\":true}");
  restartRequested   = true;
  restartRequestedAt = millis();
}

// ======================= Statische Dateien =======================
// Eine Stelle für alle vier. Vorher standen hier vier Kopien desselben
// Musters, die schon auseinandergelaufen waren: Cache-Header gab es nur beim
// 192er-Logo, und dessen `Expires: 2592000` war kein HTTP-Datum, wirkte also
// als "längst abgelaufen".
//
// Der Wächter fragt zusätzlich nach `pfad + ".gz"`: AsyncFileResponse liefert
// die gepackte Fassung samt Content-Encoding aus, aber nur wenn die
// unkomprimierte Datei fehlt (WebResponses.cpp:511). Genau so liegen CSS und
// JavaScript im Dateisystem — siehe tools/gzip_assets.py.
void sendStatic(AsyncWebServerRequest *request, const char* path,
                const char* type, uint32_t cacheSeconds = 0) {
  if (!SPIFFS.exists(path) && !SPIFFS.exists(String(path) + ".gz")) {
    request->send(404, "text/plain", String(path) + " nicht im Dateisystem");
    return;
  }

  AsyncWebServerResponse *response = request->beginResponse(SPIFFS, path, type);
  if (cacheSeconds) {
    response->addHeader("Cache-Control",
                        "public, max-age=" + String(cacheSeconds) + ", immutable");
  }
  request->send(response);
}

// Liefert eine einkompilierte, gzip-gepackte Datei aus include/web_assets.h.
// beginResponse_P liest direkt aus dem Flash -- anders als bei generatePage()
// landet hier nichts im Heap.
//
// Kein langes Caching: CSS und JS aendern sich mit der Firmware, und nach
// einem Update soll der Browser die neue Fassung holen statt die alte aus
// seinem Zwischenspeicher zu zeigen.
void sendEmbedded(AsyncWebServerRequest *request, const uint8_t* data,
                  size_t len, const char* type) {
  AsyncWebServerResponse *response = request->beginResponse_P(200, type, data, len);
  response->addHeader("Content-Encoding", "gzip");
  response->addHeader("Cache-Control", "no-cache");
  request->send(response);
}

// Logos tragen einen Monat Cache, CSS und JavaScript nicht: die ändern sich
// mit jeder Firmware, und ein zäher Cache war hier schon einmal die Ursache
// für scheinbar nicht ankommende Änderungen.
void handleCSS(AsyncWebServerRequest *request) {
  sendEmbedded(request, STYLE_MIN_CSS_GZ, STYLE_MIN_CSS_GZ_LEN, "text/css");
}

void handleScript(AsyncWebServerRequest *request) {
  sendEmbedded(request, SCRIPT_JS_GZ, SCRIPT_JS_GZ_LEN, "application/javascript");
}

void handleLogo192(AsyncWebServerRequest *request) {
  sendStatic(request, "/logo-192.png", "image/png", 2592000);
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
      { "src": "logo-192.png", "sizes": "192x192", "type": "image/png", "purpose": "any" }
    ]
  })";
  request->send(200, "application/manifest+json", manifest);
}

void handleServiceWorker(AsyncWebServerRequest *request) {
  // Die Liste enthielt '/index.html' und '/?source=pwa' — fuer beide gibt es
  // weder eine Route noch onNotFound. cache.addAll() lehnt bei der ersten 404
  // ab, damit scheiterte 'install', und der Cache griff nie. Jetzt stehen nur
  // Pfade drin, die der Server auch beantwortet.
  //
  // CACHE_NAME traegt die Firmware-Version: ein Update bekommt dadurch einen
  // eigenen Cache, statt die alte Oberflaeche weiterzureichen. Der
  // activate-Zweig raeumt die Vorgaenger weg.
  String js = R"(
    const CACHE_NAME = 'traillightpro-)";
  js += FW_VERSION;
  js += R"(';
    const ASSETS = ['/', '/manifest.json', '/style.css', '/script.js', '/logo-192.png'];
    self.addEventListener('install', (e) => {
      e.waitUntil(caches.open(CACHE_NAME).then(cache => cache.addAll(ASSETS)).then(() => self.skipWaiting()));
    });
    self.addEventListener('activate', (e) => {
      e.waitUntil(caches.keys().then(keys => Promise.all(
        keys.filter(k => k !== CACHE_NAME).map(k => caches.delete(k))
      )).then(() => self.clients.claim()));
    });
    self.addEventListener('fetch', (e) => {
      e.respondWith(caches.match(e.request).then(response => response || fetch(e.request)));
    });
  )";
  request->send(200, "application/javascript", js);
}

void handleRoot(AsyncWebServerRequest *request) {
  String page = generatePage();
  if (page.length() == 0) {
    request->send(503, "text/plain",
                  "Zu wenig Speicher fuer die Seite - bitte neu laden");
    return;
  }
  // Hier stand eine Weiterleitung auf https://, falls ein Zwischenglied
  // X-Forwarded-Proto setzt. Das Geraet hat aber weder TLS noch einen Proxy
  // davor -- der Browser waere auf eine Adresse geschickt worden, die nie
  // jemand beantwortet, und die Oberflaeche waere weg gewesen.
  request->send(200, "text/html", page);
}

// Ohne onNotFound antwortet der Server auf jeden unbekannten Pfad mit
// 500 und leerem Körper: Der Catch-All-Handler der Bibliothek ruft seine
// Callback-Funktion auf und sendet 500, wenn keine gesetzt ist
// (WebHandlerImpl.h:131-134). Einen eingebauten 404-Pfad gibt es nicht.
//
// Das ist mehr als ein Schönheitsfehler. Ein 500 heißt für den Browser
// „mein Fehler, versuch es später wieder", ein 404 „das gibt es hier
// nicht" — Caches und Service Worker behandeln beides verschieden.
//
// Der angefragte Pfad wird maskiert zurückgegeben: er kommt vom Aufrufer
// und darf nicht ungeprüft in eine Antwort geraten, auch nicht in eine
// als text/plain ausgelieferte.
void handleNotFound(AsyncWebServerRequest *request) {
  request->send(404, "text/plain",
                htmlEscape(request->url()) + " gibt es hier nicht");
}

// ======================= setup / loop =======================
void setup() {
  // Ausgänge zuerst — vor Serial, EEPROM und allem anderen.
  // Bis hierher sind die Gate-Pegel undefiniert, und dahinter liegen bis zu
  // 60 W. Stand setupPins() weiter unten, blieb das bei hinterlegter, aber
  // nicht erreichbarer SSID zehn Sekunden lang so; scheitert dann auch noch
  // softAP(), startet das Gerät neu und erreicht die Zeile nie.
  //
  // Das Strapping-Problem an GPIO 12 (MTDI) löst das NICHT: dessen Pegel
  // wird vor dem ersten Befehl gelatcht, dafür braucht es einen externen
  // Pulldown (siehe docs/HARDWARE.md).
  setupPins();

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
  // begin(false): NICHT automatisch formatieren. Das `true` hier hätte beim
  // ersten Mountfehler die Partition plattgemacht — und damit die
  // Oberflächendateien endgültig gelöscht. Gewonnen wäre nichts: ein frisch
  // formatiertes, leeres Dateisystem liefert genauso 404 wie ein kaputtes,
  // nur ist der Inhalt dann auch weg. Beide Fälle heilt ohnehin nur
  // `pio run -t uploadfs`.
  if (!SPIFFS.begin(false)) {
    // Ohne Dateisystem kommt die Seite zwar (das HTML steckt in der Firmware),
    // aber ohne Stil und ohne JavaScript ist sie funktionslos. Das muss man
    // am Gerät sehen können, nicht nur im Serial-Log.
    spiffsOk = false;
    currentStatus = STATUS_ERROR;
    Serial.println(F("SPIFFS lässt sich nicht einbinden — Oberfläche fehlt."));
    Serial.println(F("  Abhilfe: pio run -t uploadfs"));
  }

  // WLAN
  WiFi.setAutoReconnect(true);
  // persistent(false): die Zugangsdaten stehen in unserem EEPROM. Mit true
  // legt der ESP zusaetzlich eine eigene Kopie im NVS an und verbindet damit
  // beim Boot auf eigene Faust — eine zweite Wahrheit, die bei falschen
  // Daten ebenfalls endlos gegen das Netz laeuft und den AP stoert.
  WiFi.persistent(false);
  connectToWiFi();

  // Fernbedienung (BLE). Die Ausgänge stehen schon seit dem Anfang von
  // setup(), die erste Taste kann also sofort schalten.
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
  server.on("/remote/config", HTTP_GET,  handleRemoteConfig);
  server.on("/remote/save",   HTTP_POST, handleRemoteSave);
  server.on("/remote/scan",   HTTP_GET,  handleRemoteScan);
  server.on("/remote/scan",   HTTP_POST, handleRemoteScan);
  server.on("/remote/action", HTTP_POST, handleRemoteAction);
  server.on("/update/info", HTTP_GET, handleUpdateInfo);
  server.on("/update", HTTP_POST, handleUpdateDone, handleUpdateUpload);
  server.onNotFound(handleNotFound);
  server.begin();

  // Einmal messen, BEVOR die erste LED-Szene gewählt wird. Sonst steht
  // batteryPercent noch auf 0, der Zweig "Akku kritisch" hat hohe Priorität
  // und die LED blinkt nach jedem Einschalten eine halbe Minute im
  // Kritisch-Takt — bei vollem Akku, und ausgerechnet in der Bootphase,
  // in der man die Muster für AP-Modus und Verbinden sehen möchte.
  getBatteryStatus();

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

  // Angemeldeter Neustart. Die Frist gibt der Antwort Zeit, den Socket zu
  // verlassen; danach zuerst die Ausgänge abwerfen, damit keine Lampe über
  // den Neustart hinweg brennt.
  if (restartRequested && millis() - restartRequestedAt > 800) {
    restartRequested = false;
    Serial.println(F("[SYS] Neustart nach WLAN-Aenderung"));
    applyStateMask(0);
    blinkRestartPattern();        // hier ist Blockieren unschädlich
    ESP.restart();
  }

  // Befund 22: WLAN-Verlust im Betrieb. Die Station versucht es dank
  // setAutoReconnect selbst wieder; erst wenn das über WIFI_LOST_GRACE_MS
  // nicht klappt, kommt der AP hoch. Vorher gab es diesen Weg gar nicht —
  // fiel der Router aus, blieb currentStatus für immer auf WIFI_CONNECTED
  // und es gab keinen Bedienweg mehr.
  if (!isAPMode() && currentStatus == STATUS_WIFI_CONNECTED) {
    if (WiFi.status() == WL_CONNECTED) {
      staLostSince = 0;
    } else {
      if (staLostSince == 0) {
        staLostSince = millis();
        Serial.println(F("[WLAN] Verbindung verloren, warte auf Rückkehr"));
      } else if (millis() - staLostSince > WIFI_LOST_GRACE_MS) {
        Serial.println(F("[WLAN] bleibt weg — schalte auf Access Point um"));
        // Dieselbe Reihenfolge wie im Fehlerpfad von connectToWiFi():
        // Station stilllegen, sonst reisst sie den AP vom Kanal.
        WiFi.setAutoReconnect(false);
        WiFi.disconnect(false, false);
        WiFi.mode(WIFI_AP);
        delay(100);
        setupAccessPoint();
        staLostSince = 0;
      }
    }
  }

  // Batterieschutz: nach Ruhezeit in den Tiefschlaf. Geprueft wird auch,
  // wenn nichts brennt — gerade der vergessene Leerlauf ist der teure Fall.
  static unsigned long lastShutoffCheck = 0;
  if (shutoffMinutes > 0 && !otaActive && millis() - lastShutoffCheck > 1000) {
    lastShutoffCheck = millis();
    if (millis() - lastSwitchActivity > (unsigned long)shutoffMinutes * 60000UL) {
      enterDeepSleep();    // kehrt nicht zurueck
    }
  }

  // Bricht der Browser mitten im Upload weg, kommt kein abschliessender
  // Aufruf mehr. Ohne diesen Waechter blieben otaActive und damit die
  // ausgesetzte Ruheabschaltung bis zum naechsten Neustart stehen.
  // Erst den Zeitstempel lesen, dann die Uhr — und vorzeichenbehaftet
  // vergleichen. Beides ist nötig, weil der AsyncTCP-Task (Priorität 10)
  // `loop()` (Priorität 1) an jeder Stelle verdrängen darf:
  //
  //   1. loop() liest millis()            -> 20050
  //   2. AsyncTCP verarbeitet einen Block -> otaLastChunk = 20092
  //   3. loop() liest otaLastChunk        -> liegt in der Zukunft
  //   4. 20050 - 20092 laeuft ueber       -> 4.294.967.254 > 30000
  //
  // Der Waechter hat auf diesem Weg reihenweise gesunde Uebertragungen
  // abgeschossen, unregelmaessig und umso haeufiger, je dichter die Bloecke
  // kamen. In dieser Reihenfolge ist `jetzt` nie aelter als `letzter`, und
  // die Signed-Differenz faengt einen verbliebenen Vorsprung als kleine
  // negative Zahl ab, statt ihn zu einer riesigen positiven zu machen.
  // otaActive MUSS zuerst geprüft werden. Wer die Werte vorher liest, hat
  // nur die eine Hälfte des Problems gelöst: startet der Upload zwischen
  // dem Lesen und der Prüfung, ist otaActive plötzlich wahr — gerechnet
  // wird aber mit einem Zeitstempel vom letzten Mal.
  //
  // In dieser Reihenfolge trägt die Kette: Der Handler setzt otaLastChunk
  // vor otaActive, beide sind volatile und werden daher nicht umsortiert.
  // Wer hier otaActive wahr sieht, sieht auch den frischen Zeitstempel.
  if (otaActive) {
    unsigned long letzter = otaLastChunk;
    unsigned long jetzt   = millis();
    if ((long)(jetzt - letzter) > (long)OTA_STALL_MS) {
      otaFail("Verbindung während der Übertragung abgebrochen");
    }
  }

  // Akku alle 30 Sekunden aktualisieren
  static unsigned long lastBatteryCheck = 0;
  if (millis() - lastBatteryCheck > 30000) {
    getBatteryStatus();
    lastBatteryCheck = millis();
  }
}
