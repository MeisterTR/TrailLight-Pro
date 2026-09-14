/* tlp_ble.h — BLE-Anbindung der TrailLightPro-Fernbedienung.
 *
 * Kapselt Scan, Verbindung, Bonding, Reconnect und die Tastenbelegung.
 * Ergebnis ist eine Aktions-ID, die main.cpp auf die Ausgaenge umsetzt —
 * diese Einheit kennt die Lampen nicht.
 *
 * Aufteilung der Tasks:
 *   - Der NimBLE-Host-Task ruft nur die Notify-Callbacks. Die legen die
 *     erkannte Taste in eine Queue, mehr nicht.
 *   - Alles Langsame (verbinden, abonnieren, Queue leeren) laeuft in
 *     TlpBle::loop() aus dem Arduino-loop().
 *   - Die Webhandler (AsyncTCP-Task) setzen nur Wuensche, sie blockieren nie.
 */
#pragma once
#include <Arduino.h>
#include "tlp_remote.h"

namespace TlpBle {

/* Wird bei jedem erkannten Tastendruck aus loop() heraus gerufen. */
typedef void (*ButtonHandler)(TlpButton button, uint8_t actionId);

void begin(ButtonHandler handler);
void loop();

/* --- Konfiguration ---------------------------------------------------- */
bool    isEnabled();
/* hasAddress() entfiel: oeffentliche API ohne Aufrufer. Wer wissen will,
 * ob ein Geraet eingetragen ist, fragt addressString() auf Leere ab.      */
String  addressString();        /* "aa:bb:cc:dd:ee:ff" oder "" */
uint8_t addressType();
String  remoteName();

/* Belegung: button 1..TLP_BUTTON_COUNT (TLP_HOCH .. TLP_UNTEN_RECHTS). */
uint8_t mappingFor(TlpButton button);

/* Uebernimmt Belegung + Geraet und schreibt ins EEPROM. mapping zeigt auf
 * TLP_BUTTON_COUNT Aktions-IDs in Enum-Reihenfolge.                       */
/* Liefert false, wenn die MAC nicht verwertbar war. Die uebrige
 * Konfiguration wird trotzdem uebernommen; das bisherige Geraet bleibt
 * dann unveraendert stehen, statt durch eine halbe Adresse ersetzt zu
 * werden.                                                                */
bool    applyConfig(bool enabled, const String& mac, uint8_t addrType,
                    const String& name, const uint8_t* mapping);

/* --- Status ------------------------------------------------------------ */
bool    isConnected();
String  statusText();           /* "aus" | "sucht" | "verbindet" | ... */
TlpButton lastButton();
unsigned long lastButtonAge();  /* ms seit letztem Tastendruck, 0 = nie */

/* --- Aktionen aus dem Webinterface ------------------------------------ */
void    requestScan(uint8_t seconds = 6);
bool    scanBusy();
String  scanResultsJson();
void    requestConnect();
void    requestDisconnect();
void    requestForget();        /* Bonds loeschen + trennen */

}  // namespace TlpBle
