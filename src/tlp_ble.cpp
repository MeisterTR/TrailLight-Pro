#include "tlp_ble.h"

#include <EEPROM.h>
#include <NimBLEDevice.h>
#include "tlp_eeprom.h"

// ======================= EEPROM-Layout ==================================
// Die Adressen stehen in include/tlp_eeprom.h, gemeinsam mit denen aus
// main.cpp. Dort faengt der Compiler auch Ueberlappungen ab.
#define EEPROM_SIZE          TLP_EE_SIZE
#define RM_MAGIC_ADDR        TLP_EE_RM_MAGIC
#define RM_MAGIC_VALUE       TLP_EE_RM_MAGIC_VALUE
#define RM_ENABLED_ADDR      TLP_EE_RM_ENABLED
#define RM_HAVEADDR_ADDR     TLP_EE_RM_HAVEADDR
#define RM_ADDRTYPE_ADDR     TLP_EE_RM_ADDRTYPE
#define RM_MAC_ADDR          TLP_EE_RM_MAC
#define RM_MAP_ADDR          TLP_EE_RM_MAP
#define RM_NAME_ADDR         TLP_EE_RM_NAME
#define RM_NAME_LEN          TLP_EE_RM_NAME_LEN

// ======================= HID-UUIDs ======================================
static const NimBLEUUID SVC_HID    ((uint16_t)0x1812);
static const NimBLEUUID CHR_REPORT ((uint16_t)0x2A4D);
static const NimBLEUUID CHR_PROTO  ((uint16_t)0x2A4E);
static const NimBLEUUID DSC_REPREF ((uint16_t)0x2908);

// ======================= Konfiguration ==================================
struct RemoteCfg {
  bool    enabled   = false;
  bool    haveAddr  = false;
  uint8_t addrType  = BLE_ADDR_PUBLIC;
  uint8_t mac[6]    = { 0, 0, 0, 0, 0, 0 };
  char    name[RM_NAME_LEN + 1] = { 0 };
  /* Voreinstellung, Reihenfolge = TlpButton 1..7. IDs siehe Aktionstabelle
   * in main.cpp: 3/4 Blinker, 5 Bremse, 9/10 Schlusslichter ein/aus,
   * 6 Nebel, 7 Rueckfahr.                                                 */
  uint8_t map[TLP_BUTTON_COUNT] = { 9, 10, 3, 4, 5, 6, 7 };
};

static RemoteCfg g_cfg;

/* Schlaeft die Remote, laeuft jeder Versuch in den Timeout und blockiert
 * solange den loop(). Der Abstand waechst deshalb nach jedem Fehlschlag,
 * bis maximal RECONNECT_MAX_MS, und faellt bei Erfolg zurueck. Die Remote
 * wirbt nach einem Tastendruck lange genug, dass der Deckel sie erwischt.  */
#define RECONNECT_MIN_MS      5000
#define RECONNECT_MAX_MS      20000
#define CONNECT_TIMEOUT_S     4

// ======================= Laufzeit =======================================
static TlpRemote             g_decoder;
static TlpBle::ButtonHandler g_handler   = nullptr;
static NimBLEClient*         g_client    = nullptr;
static uint16_t              g_handle[3] = { 0, 0, 0 };   // Report-ID 3,4,5

static volatile bool g_connected      = false;
static volatile bool g_subscribed     = false;
static volatile bool g_wantConnect    = false;
static volatile bool g_wantDisconnect = false;   // Nutzer will trennen
static volatile bool g_wantRelink     = false;   // Geraet gewechselt: neu aufbauen
static volatile bool g_wantForget     = false;
static volatile bool g_wantScan       = false;   // Scan aus dem Webtask gewuenscht
static volatile bool g_wantDecReset   = false;   // Decoder im Host-Task zuruecksetzen
static volatile bool g_scanRunning    = false;
static volatile bool g_scanDone       = false;
static uint8_t       g_scanSeconds    = 6;

static uint8_t       g_subscribeFails = 0;   // misslungene Abo-Anlaeufe
static unsigned long g_lastTry     = 0;
static unsigned long g_retryDelay  = RECONNECT_MIN_MS;
static unsigned long g_lastPress   = 0;
static TlpButton     g_lastButton  = TLP_NONE;
static bool          g_autoConnect = false;   // nach "trennen" aus, bis "verbinden"

/* --- Wunschpuffer fuer die Konfiguration -------------------------------
 * Der Header sagt zu, dass Webhandler nur Wuensche setzen. applyConfig()
 * war der einzige Pfad, der direkt schrieb -- aus dem AsyncTCP-Task, in
 * denselben g_cfg, den loop() gerade liest. Stand loop() zwischen Pruefung
 * und cfgAddress(), verband es gegen eine halb ueberschriebene Adresse;
 * ein Tastendruck im Moment des Speicherns loeste eine Mischung aus alter
 * und neuer Belegung aus. Zusaetzlich lief saveConfig() mit EEPROM.commit()
 * auf dem 4096-Byte-Stack des Webtasks.
 * Jetzt prueft der Webtask nur und legt das Ergebnis hier ab.            */
struct PendingCfg {
  bool    enabled     = false;
  bool    applyAddr   = false;   /* Adresse und Name uebernehmen?        */
  bool    haveAddr    = false;
  uint8_t addrType    = BLE_ADDR_PUBLIC;
  uint8_t mac[6]      = { 0, 0, 0, 0, 0, 0 };
  char    name[RM_NAME_LEN + 1] = { 0 };
  bool    haveMapping = false;
  uint8_t map[TLP_BUTTON_COUNT] = { 0 };
};
static PendingCfg   g_pending;
static volatile bool g_wantApply = false;
static portMUX_TYPE  g_cfgMux    = portMUX_INITIALIZER_UNLOCKED;

// --- Tastenqueue: der Host-Task schreibt, loop() liest ------------------
#define BTN_QUEUE_LEN 8
static volatile uint8_t g_btnQueue[BTN_QUEUE_LEN];
static volatile uint8_t g_btnHead = 0, g_btnTail = 0;
static portMUX_TYPE     g_btnMux  = portMUX_INITIALIZER_UNLOCKED;

static void queueButton(TlpButton b)
{
  portENTER_CRITICAL(&g_btnMux);
  uint8_t next = (uint8_t)((g_btnHead + 1) % BTN_QUEUE_LEN);
  if (next != g_btnTail) {          // voll -> neuesten verwerfen
    g_btnQueue[g_btnHead] = (uint8_t)b;
    g_btnHead = next;
  }
  portEXIT_CRITICAL(&g_btnMux);
}

static TlpButton dequeueButton()
{
  TlpButton b = TLP_NONE;
  portENTER_CRITICAL(&g_btnMux);
  if (g_btnTail != g_btnHead) {
    b = (TlpButton)g_btnQueue[g_btnTail];
    g_btnTail = (uint8_t)((g_btnTail + 1) % BTN_QUEUE_LEN);
  }
  portEXIT_CRITICAL(&g_btnMux);
  return b;
}

// --- Scan-Ergebnisse ---------------------------------------------------
#define SCAN_MAX 20
struct ScanEntry {
  char    mac[18];
  char    name[RM_NAME_LEN + 1];
  int     rssi;
  uint8_t addrType;
  bool    hid;
};
static ScanEntry g_scan[SCAN_MAX];

/* Geschrieben vom NimBLE-Host-Task, gelesen vom AsyncTCP-Task, zurueckgesetzt
 * aus loop(). Nur der Zaehler braucht Schutz: Eintraege werden ausschliesslich
 * angehaengt und erst VOLLSTAENDIG gefuellt, bevor der Zaehler steigt. Wer
 * unter dem Mutex eine Zahl n liest, sieht damit garantiert n fertige
 * Eintraege -- lange Sperren beim JSON-Bauen sind so nicht noetig.
 * Frueher war der Zaehler nicht einmal volatile: ein Poll konnte die Luecke
 * zwischen strncpy und g_scanCount++ treffen und einen halb beschriebenen
 * Eintrag als rohes JSON an den Browser schicken.                          */
static volatile uint8_t g_scanCount = 0;
static portMUX_TYPE     g_scanMux   = portMUX_INITIALIZER_UNLOCKED;

static uint8_t scanCountSnapshot()
{
  portENTER_CRITICAL(&g_scanMux);
  uint8_t n = g_scanCount;
  portEXIT_CRITICAL(&g_scanMux);
  return n;
}

// ======================= EEPROM ========================================
static void saveConfig()
{
  EEPROM.begin(EEPROM_SIZE);
  EEPROM.write(RM_MAGIC_ADDR,    RM_MAGIC_VALUE);
  EEPROM.write(RM_ENABLED_ADDR,  g_cfg.enabled  ? 1 : 0);
  EEPROM.write(RM_HAVEADDR_ADDR, g_cfg.haveAddr ? 1 : 0);
  EEPROM.write(RM_ADDRTYPE_ADDR, g_cfg.addrType);
  for (int i = 0; i < 6; i++)                EEPROM.write(RM_MAC_ADDR + i, g_cfg.mac[i]);
  for (int i = 0; i < TLP_BUTTON_COUNT; i++) EEPROM.write(RM_MAP_ADDR + i, g_cfg.map[i]);
  for (int i = 0; i < RM_NAME_LEN; i++)      EEPROM.write(RM_NAME_ADDR + i, g_cfg.name[i]);
  EEPROM.commit();
  EEPROM.end();
}

static void loadConfig()
{
  EEPROM.begin(EEPROM_SIZE);
  if (EEPROM.read(RM_MAGIC_ADDR) != RM_MAGIC_VALUE) {
    EEPROM.end();
    saveConfig();                    // Erstinitialisierung mit Defaults
    return;
  }

  g_cfg.enabled  = EEPROM.read(RM_ENABLED_ADDR)  == 1;
  g_cfg.haveAddr = EEPROM.read(RM_HAVEADDR_ADDR) == 1;
  g_cfg.addrType = EEPROM.read(RM_ADDRTYPE_ADDR);
  if (g_cfg.addrType > BLE_ADDR_RANDOM_ID) g_cfg.addrType = BLE_ADDR_PUBLIC;

  for (int i = 0; i < 6; i++) g_cfg.mac[i] = EEPROM.read(RM_MAC_ADDR + i);

  for (int i = 0; i < TLP_BUTTON_COUNT; i++) {
    uint8_t v = EEPROM.read(RM_MAP_ADDR + i);
    if (v == 0xFF) v = 0;            // leeres EEPROM = keine Funktion
    g_cfg.map[i] = v;
  }

  memset(g_cfg.name, 0, sizeof(g_cfg.name));
  for (int i = 0; i < RM_NAME_LEN; i++) {
    uint8_t b = EEPROM.read(RM_NAME_ADDR + i);
    if (b == 0x00 || b == 0xFF) break;
    if (b >= 32 && b <= 126) g_cfg.name[i] = (char)b;
  }
  EEPROM.end();
}

// ======================= Hilfen ========================================
static bool parseMac(const String& s, uint8_t out[6])
{
  /* Genau "aa:bb:cc:dd:ee:ff": 17 Zeichen, Doppelpunkte an festen Stellen.
   * Ohne diese Pruefung schluckt %x auch "ffff" — die Umwandlung ist gierig
   * und kennt keine Feldbreite.                                           */
  if (s.length() != 17) return false;
  for (int i = 2; i < 17; i += 3) if (s[i] != ':') return false;

  unsigned int vals[6];
  if (sscanf(s.c_str(), "%x:%x:%x:%x:%x:%x",
             &vals[0], &vals[1], &vals[2], &vals[3], &vals[4], &vals[5]) != 6) {
    return false;
  }

  /* Erst vollstaendig pruefen, dann schreiben. Frueher ging die Schleife
   * direkt auf g_cfg.mac los und hinterliess bei ungueltiger Eingabe eine
   * halb ueberschriebene Adresse, die saveConfig() dauerhaft festhielt —
   * das Geraet verband danach gegen eine Phantomadresse.                  */
  uint8_t tmp[6];
  for (int i = 0; i < 6; i++) {
    if (vals[i] > 255) return false;
    tmp[i] = (uint8_t)vals[i];
  }
  memcpy(out, tmp, sizeof(tmp));
  return true;
}

/* NimBLEAddress haelt die Bytes in umgekehrter Reihenfolge (LSB zuerst),
 * die Textform "aa:bb:.." ist MSB zuerst.                                 */
static NimBLEAddress cfgAddress()
{
  ble_addr_t a;
  a.type = g_cfg.addrType;
  for (int i = 0; i < 6; i++) a.val[i] = g_cfg.mac[5 - i];
  return NimBLEAddress(a);
}

static void copyName(char* dst, size_t dstLen, const std::string& src)
{
  memset(dst, 0, dstLen);
  size_t n = src.length();
  if (n > dstLen - 1) n = dstLen - 1;
  /* Der Name kommt von einem fremden Geraet in Funkreichweite. Neben den
   * JSON-kritischen Zeichen fliegen auch spitze Klammern raus: der Name
   * landet in der Oberflaeche, und dort steht im selben Dokument das
   * WLAN-Passwort. Die Oberflaeche setzt ihn zusaetzlich ueber textContent
   * ins DOM -- doppelt gemoppelt ist hier richtig.                        */
  for (size_t i = 0; i < n; i++) {
    char c = src[i];
    bool ok = (c >= 32 && c <= 126)
              && c != '"' && c != '\\' && c != '<' && c != '>' && c != '&';
    dst[i] = ok ? c : '?';
  }
}

static uint8_t idForHandle(uint16_t h)
{
  for (int i = 0; i < 3; i++) if (g_handle[i] == h) return (uint8_t)(i + 3);
  return 0;
}

// ======================= NimBLE-Callbacks ==============================
/* Laeuft im NimBLE-Host-Task: nichts Langes, kein delay(). ID 5 feuert im
 * 35-ms-Takt durch, der Callback muss billig bleiben.                     */
static void onReport(NimBLERemoteCharacteristic* pChr,
                     uint8_t* d, size_t len, bool isNotify)
{
  /* Einziger Zugriff auf den Decoder, und er liegt im Host-Task. */
  if (g_wantDecReset) {
    g_wantDecReset = false;
    g_decoder.reset();
  }
  TlpButton b = g_decoder.feed(idForHandle(pChr->getHandle()), d, len, millis());
  if (b != TLP_NONE) queueButton(b);
}

class ClientCallbacks : public NimBLEClientCallbacks {
  void onConnect(NimBLEClient* c) {
    g_connected = true;
    Serial.println(F("[BLE] verbunden"));
  }
  void onDisconnect(NimBLEClient* c) {
    g_connected      = false;
    g_subscribed     = false;
    g_subscribeFails = 0;
    Serial.println(F("[BLE] getrennt"));
  }
  uint32_t onPassKeyRequest()       { return 0; }
  bool     onConfirmPIN(uint32_t p) { return true; }
  void     onAuthenticationComplete(ble_gap_conn_desc* desc) {
    if (!desc->sec_state.encrypted) {
      Serial.println(F("[BLE] Verschluesselung fehlgeschlagen - keine Reports"));
    }
  }
};
static ClientCallbacks g_clientCallbacks;

class ScanCallbacks : public NimBLEAdvertisedDeviceCallbacks {
  void onResult(NimBLEAdvertisedDevice* dev) {
    uint8_t n = scanCountSnapshot();
    if (n >= SCAN_MAX) return;

    std::string mac = dev->getAddress().toString();
    for (uint8_t i = 0; i < n; i++) {
      if (strcmp(g_scan[i].mac, mac.c_str()) == 0) return;   // Dublette
    }

    ScanEntry& e = g_scan[n];
    strncpy(e.mac, mac.c_str(), sizeof(e.mac) - 1);
    e.mac[sizeof(e.mac) - 1] = 0;
    copyName(e.name, sizeof(e.name), dev->haveName() ? dev->getName() : std::string(""));
    e.rssi     = dev->getRSSI();
    e.addrType = dev->getAddress().getType();
    e.hid      = dev->isAdvertisingService(SVC_HID);

    /* Erst jetzt sichtbar machen. */
    portENTER_CRITICAL(&g_scanMux);
    g_scanCount = (uint8_t)(n + 1);
    portEXIT_CRITICAL(&g_scanMux);
  }
};
static ScanCallbacks g_scanCallbacks;

static void onScanComplete(NimBLEScanResults results)
{
  g_scanRunning = false;
  g_scanDone    = true;
}

// ======================= Verbinden / Abonnieren ========================
/* Die Report-Reference direkt nach dem Verbinden zu lesen schlaegt
 * gelegentlich fehl (rc=10), die Verbindung ist dann noch nicht ruhig.
 * Laeuft im Arduino-loop(), delay() ist hier erlaubt.                     */
static NimBLERemoteDescriptor* reportRefWithRetry(NimBLERemoteCharacteristic* pChr)
{
  for (int attempt = 0; attempt < 3; attempt++) {
    NimBLERemoteDescriptor* pRef = pChr->getDescriptor(DSC_REPREF);
    if (pRef) return pRef;
    delay(120);
  }
  return nullptr;
}

static bool subscribeRemote(NimBLEClient* client)
{
  NimBLERemoteService* pHid = client->getService(SVC_HID);
  if (!pHid) {
    Serial.println(F("[BLE] kein HID-Service - falsches Geraet?"));
    return false;
  }

  /* Report Protocol Mode erzwingen. Im Boot Mode fehlen Kanaele. */
  NimBLERemoteCharacteristic* pMode = pHid->getCharacteristic(CHR_PROTO);
  if (pMode) { uint8_t m = 0x01; pMode->writeValue(&m, 1, false); }

  memset(g_handle, 0, sizeof(g_handle));
  /* NICHT hier zuruecksetzen: subscribeRemote laeuft im loop()-Task,
   * waehrend der Host-Task auf dem anderen Kern weiter einspeist. Der
   * Wunsch wird nur gesetzt, ausgefuehrt wird er beim naechsten Report --
   * also genau dort, wo auch feed() laeuft.                              */
  g_wantDecReset = true;

  std::vector<NimBLERemoteCharacteristic*>* chrs = pHid->getCharacteristics(true);
  int n = 0;

  for (size_t i = 0; i < chrs->size(); i++) {
    NimBLERemoteCharacteristic* pChr = (*chrs)[i];
    if (!pChr->getUUID().equals(CHR_REPORT) || !pChr->canNotify()) continue;

    NimBLERemoteDescriptor* pRef = reportRefWithRetry(pChr);
    if (!pRef) continue;
    std::string v = pRef->readValue();
    if (v.size() < 2 || (uint8_t)v[1] != 0x01) continue;   /* nur Input */

    uint8_t id = (uint8_t)v[0];
    if (id < 3 || id > 5) continue;        /* ID 2 sendet nie */

    g_handle[id - 3] = pChr->getHandle();
    if (pChr->subscribe(true, onReport)) n++;
  }

  Serial.printf("[BLE] %d von 3 Kanaelen abonniert\n", n);
  return n == 3;
}

/* Abonnieren und bei Teilerfolg nicht gleich alles hinwerfen: die
 * Verbindung steht ja, nur die Kanaele fehlen. Erst nach mehreren
 * vergeblichen Anlaeufen wird getrennt und frisch aufgebaut.              */
static void trySubscribe()
{
  g_subscribed = subscribeRemote(g_client);
  if (g_subscribed) {
    g_subscribeFails = 0;
    g_retryDelay     = RECONNECT_MIN_MS;   // wieder im kurzen Takt
    return;
  }

  if (++g_subscribeFails < 3) {
    Serial.printf("[BLE] Kanaele unvollstaendig (Versuch %u) - bleibe verbunden\n",
                  g_subscribeFails);
    return;
  }
  Serial.println(F("[BLE] Kanaele bleiben unvollstaendig - trenne"));
  g_subscribeFails = 0;
  g_client->disconnect();
}

static void doConnect()
{
  if (!g_cfg.haveAddr) return;

  /* Schon verbunden? Ein zweiter connect() quittiert NimBLE mit
   * "Client busy" und reisst dabei die bestehende Verbindung ab. Fehlen
   * nur die Abos, hier nachholen statt neu zu verbinden.                  */
  if (g_client && g_client->isConnected()) {
    if (!g_subscribed) trySubscribe();
    return;
  }

  if (!g_client) {
    g_client = NimBLEDevice::createClient();
    g_client->setClientCallbacks(&g_clientCallbacks, false);
    g_client->setConnectTimeout(CONNECT_TIMEOUT_S);
  }

  Serial.printf("[BLE] verbinde mit %s (Typ %u) ...\n",
                TlpBle::addressString().c_str(), g_cfg.addrType);
  if (!g_client->connect(cfgAddress(), true)) {
    int rc = g_client->getLastError();
    /* rc 13 = BLE_HS_ETIMEOUT: die Remote wirbt nicht, sie schlaeft. Dann
     * nicht im 5-s-Takt weiterhaemmern — jeder Versuch blockiert den
     * loop() bis zum Timeout.                                             */
    g_retryDelay *= 2;
    if (g_retryDelay > RECONNECT_MAX_MS) g_retryDelay = RECONNECT_MAX_MS;
    Serial.printf("[BLE] Verbindung fehlgeschlagen (rc=%d%s) - naechster Versuch in %lu s\n",
                  rc, rc == 13 ? ", Zeitueberschreitung: Remote schlaeft" : "",
                  g_retryDelay / 1000);
    return;
  }

  /* HID liefert Reports nur ueber eine verschluesselte Verbindung. */
  if (!g_client->secureConnection()) {
    /* Derselbe Rueckzieh-Abstand wie im Connect-Fehlerpfad. Passt das
     * Bonding nicht mehr, gelingt connect() jedes Mal und nur das Pairing
     * scheitert — ohne Verdopplung liefe das alle 5 s mit vollem
     * Verbindungsaufbau, der den loop() ein bis zwei Sekunden blockiert.  */
    g_retryDelay *= 2;
    if (g_retryDelay > RECONNECT_MAX_MS) g_retryDelay = RECONNECT_MAX_MS;
    Serial.printf("[BLE] Pairing fehlgeschlagen (rc=%d) - Kopplung loeschen und "
                  "neu koppeln; naechster Versuch in %lu s\n",
                  g_client->getLastError(), g_retryDelay / 1000);
    g_client->disconnect();
    return;
  }

  trySubscribe();
}

static void doDisconnect()
{
  if (g_client && g_client->isConnected()) g_client->disconnect();
  g_connected  = false;
  g_subscribed = false;
}

// ======================= Oeffentliche API ==============================
namespace TlpBle {

void begin(ButtonHandler handler)
{
  g_handler = handler;
  loadConfig();

  NimBLEDevice::init("");
  NimBLEDevice::setPower(ESP_PWR_LVL_P9);
  NimBLEDevice::setSecurityAuth(true, false, true);   /* Bonding, kein MITM, SC */
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);

  NimBLEScan* pScan = NimBLEDevice::getScan();
  pScan->setAdvertisedDeviceCallbacks(&g_scanCallbacks, false);
  pScan->setActiveScan(true);
  pScan->setInterval(100);
  pScan->setWindow(80);

  g_autoConnect = g_cfg.enabled && g_cfg.haveAddr;
  Serial.printf("[BLE] Fernbedienung %s, Geraet %s\n",
                g_cfg.enabled ? "aktiv" : "aus",
                g_cfg.haveAddr ? addressString().c_str() : "nicht gesetzt");
}

void loop()
{
  /* 0. Gespeicherte Konfiguration uebernehmen. Muss vor den uebrigen
   *    Wuenschen stehen, weil sie g_wantRelink/g_wantDisconnect setzt. */
  if (g_wantApply) {
    PendingCfg p;
    portENTER_CRITICAL(&g_cfgMux);
    p = g_pending;
    g_wantApply = false;
    portEXIT_CRITICAL(&g_cfgMux);

    const bool oldHave = g_cfg.haveAddr;
    uint8_t    oldMac[6];
    memcpy(oldMac, g_cfg.mac, sizeof(oldMac));

    g_cfg.enabled = p.enabled;
    if (p.applyAddr) {
      g_cfg.haveAddr = p.haveAddr;
      g_cfg.addrType = p.addrType;
      memcpy(g_cfg.mac,  p.mac,  sizeof(g_cfg.mac));
      memcpy(g_cfg.name, p.name, sizeof(g_cfg.name));
    }
    if (p.haveMapping) {
      memcpy(g_cfg.map, p.map, sizeof(g_cfg.map));
    }

    saveConfig();                  /* EEPROM-Schreiben gehoert hierher */

    const bool addrChanged = (oldHave != g_cfg.haveAddr)
                          || memcmp(oldMac, g_cfg.mac, sizeof(oldMac)) != 0;

    if (!g_cfg.enabled) {
      g_wantDisconnect = true;     /* abgeschaltet: alles stillegen */
    } else {
      if (addrChanged) g_wantRelink = true;
      if (g_cfg.haveAddr) {
        g_autoConnect = true;
        g_lastTry     = 0;         /* beim naechsten Durchlauf gleich probieren */
      }
    }
  }

  /* 1. Wuensche aus dem Webinterface abarbeiten. */
  /* "Kopplung loeschen" heisst: das Geraet ist weg. Frueher fielen nur die
   * Bonds, MAC und Auto-Reconnect blieben stehen — das Geraet verband sich
   * nach kurzer Zeit erneut mit genau der entkoppelten Fernbedienung, und
   * weil deren alter LTK nicht mehr passte, scheiterte das Pairing endlos. */
  if (g_wantForget) {
    g_wantForget = false;
    doDisconnect();
    NimBLEDevice::deleteAllBonds();

    g_cfg.haveAddr = false;
    memset(g_cfg.mac, 0, sizeof(g_cfg.mac));
    memset(g_cfg.name, 0, sizeof(g_cfg.name));
    g_autoConnect = false;
    saveConfig();

    Serial.println(F("[BLE] Bonds geloescht, Geraet vergessen"));
  }
  /* Trennen auf Wunsch des Nutzers: Auto-Reconnect bleibt aus, bis er
   * "Verbinden" drueckt.                                                  */
  if (g_wantDisconnect) {
    g_wantDisconnect = false;
    g_autoConnect    = false;
    doDisconnect();
  }
  /* Geraet gewechselt: alte Verbindung loesen, aber den Auto-Reconnect
   * stehen lassen — sonst verbindet sich nach dem Speichern nie etwas.
   *
   * Und danach SOFORT zurueck: disconnect() ist nur ein ble_gap_terminate,
   * die Verbindung stirbt erst im Host-Task. Verbaende man im selben
   * Durchlauf weiter, griffe unten noch isConnected() und trySubscribe()
   * liefe auf der sterbenden Verbindung zum ALTEN Geraet — die neue
   * Adresse waere nie probiert worden.                                     */
  if (g_wantRelink) {
    g_wantRelink = false;
    doDisconnect();
    return;
  }
  if (g_wantConnect) {
    g_wantConnect = false;
    g_autoConnect = true;
    g_retryDelay  = RECONNECT_MIN_MS;   // bewusster Klick: sofort wieder schnell
    g_lastTry     = millis();
    doConnect();
  }

  /* 2a. Scanwunsch aus dem Webinterface ausfuehren — hier, nicht dort:
   *     der Start nimmt den NimBLE-Mutex und kann auf den Host-Task warten. */
  if (g_wantScan && !g_scanRunning) {
    g_wantScan = false;

    portENTER_CRITICAL(&g_scanMux);
    g_scanCount = 0;
    portEXIT_CRITICAL(&g_scanMux);

    g_scanRunning = true;
    NimBLEScan* pScan = NimBLEDevice::getScan();
    pScan->clearResults();
    if (!pScan->start(g_scanSeconds, onScanComplete, false)) {
      g_scanRunning = false;
      Serial.println(F("[BLE] Scan-Start fehlgeschlagen"));
    }
  }

  /* 2. Scan fertig - die Liste hat der Callback schon gefuellt. */
  if (g_scanDone) {
    g_scanDone = false;
    Serial.printf("[BLE] Scan fertig, %u Geraete\n", (unsigned)scanCountSnapshot());
  }

  /* 3. Auto-Reconnect. Die Remote schlaeft ein, das ist der Normalfall. */
  if (g_cfg.enabled && g_autoConnect && g_cfg.haveAddr &&
      !g_scanRunning && !isConnected() &&
      millis() - g_lastTry > g_retryDelay) {
    g_lastTry = millis();
    doConnect();
  }

  /* 4. Tastendruecke ausliefern. */
  TlpButton b;
  while ((b = dequeueButton()) != TLP_NONE) {
    g_lastButton = b;
    g_lastPress  = millis();
    uint8_t action = mappingFor(b);
    Serial.printf("[BLE] TASTE %s -> Aktion %u\n", tlpButtonName(b), action);
    if (g_handler && action != 0) g_handler(b, action);
  }
}

bool    isEnabled()   { return g_cfg.enabled; }
uint8_t addressType() { return g_cfg.addrType; }
String  remoteName()  { return String(g_cfg.name); }

String addressString()
{
  if (!g_cfg.haveAddr) return String("");
  char buf[18];
  snprintf(buf, sizeof(buf), "%02x:%02x:%02x:%02x:%02x:%02x",
           g_cfg.mac[0], g_cfg.mac[1], g_cfg.mac[2],
           g_cfg.mac[3], g_cfg.mac[4], g_cfg.mac[5]);
  return String(buf);
}

uint8_t mappingFor(TlpButton button)
{
  if (button < TLP_HOCH || button > TLP_UNTEN_RECHTS) return 0;
  return g_cfg.map[button - 1];
}

bool applyConfig(bool enabled, const String& mac, uint8_t addrType,
                 const String& name, const uint8_t* mapping)
{
  PendingCfg p;
  bool macOk = true;

  p.enabled = enabled;

  if (mac.length() == 0) {
    p.applyAddr = true;
    p.haveAddr  = false;                    /* Geraet loeschen */
  } else if (parseMac(mac, p.mac)) {
    p.applyAddr = true;
    p.haveAddr  = true;
    p.addrType  = (addrType <= BLE_ADDR_RANDOM_ID) ? addrType : BLE_ADDR_PUBLIC;
  } else {
    macOk = false;                          /* altes Geraet bleibt stehen */
    Serial.printf("[BLE] MAC verworfen: %s\n", mac.c_str());
  }

  /* Der Name gehoert zur Adresse. Wurde die verworfen, bleibt auch er
   * stehen — sonst hiesse "Geraet unveraendert" nur die halbe Wahrheit. */
  if (p.applyAddr) copyName(p.name, sizeof(p.name), std::string(name.c_str()));

  if (mapping) {
    p.haveMapping = true;
    for (int i = 0; i < TLP_BUTTON_COUNT; i++) p.map[i] = mapping[i];
  }

  portENTER_CRITICAL(&g_cfgMux);
  g_pending   = p;
  g_wantApply = true;
  portEXIT_CRITICAL(&g_cfgMux);

  return macOk;
}

bool isConnected()
{
  return g_connected && g_subscribed;
}

String statusText()
{
  if (g_scanRunning)                return "sucht";
  if (!g_cfg.enabled)               return "aus";
  if (!g_cfg.haveAddr)              return "kein Geraet";
  if (isConnected())                return "verbunden";
  if (g_connected && !g_subscribed) return "verbindet";
  if (!g_autoConnect)               return "getrennt (manuell)";
  return "sucht Verbindung";
}

TlpButton     lastButton()    { return g_lastButton; }
unsigned long lastButtonAge() { return g_lastPress ? (millis() - g_lastPress) : 0; }

/* Nur den Wunsch setzen, wie requestConnect/Disconnect/Forget auch.
 * Frueher startete diese Funktion den Scan direkt aus dem AsyncTCP-Task:
 * sie nahm dabei den NimBLE-Mutex und wartete auf den Host-Task -- stand
 * der gerade in einem Verbindungsaufbau, hing der Webserver bis zu vier
 * Sekunden daran.                                                          */
void requestScan(uint8_t seconds)
{
  if (g_scanRunning || g_wantScan) return;
  g_scanSeconds = (seconds < 2) ? 2 : (seconds > 15 ? 15 : seconds);
  g_wantScan    = true;
}

bool scanBusy() { return g_scanRunning; }

String scanResultsJson()
{
  const uint8_t n = scanCountSnapshot();
  String json = "[";
  for (uint8_t i = 0; i < n; i++) {
    if (i) json += ",";
    json += "{\"mac\":\"";    json += g_scan[i].mac;
    json += "\",\"name\":\""; json += g_scan[i].name;
    json += "\",\"rssi\":";   json += String(g_scan[i].rssi);
    json += ",\"type\":";     json += String(g_scan[i].addrType);
    json += ",\"hid\":";      json += (g_scan[i].hid ? "true" : "false");
    json += "}";
  }
  json += "]";
  return json;
}

void requestConnect()    { g_wantConnect    = true; }
void requestDisconnect() { g_wantDisconnect = true; }
void requestForget()     { g_wantForget     = true; }

}  // namespace TlpBle
