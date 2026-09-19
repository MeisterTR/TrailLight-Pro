/* tlp_ble.h — BLE-Anbindung der Fernbedienung.
 *
 * Unterstuetzt zwei Bauarten, die beim Verbinden an ihrer Report Map
 * auseinandergehalten werden: die TrailLightPro-Remote (meldet sich als
 * Maus, include/tlp_remote.h) und die Beauty-R1 (meldet sich als Touchpad,
 * include/beauty_remote.h). Beide haben sieben Tasten in derselben
 * Reihenfolge, deshalb gibt es nach aussen nur EINEN Tastensatz und EINE
 * Belegung — TlpButton ist hier der Tastenindex, nicht die Bauart.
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

/* Erkannte Bauart, im Klartext: "TrailLightPro", "Beauty-R1" oder
 * "unbekannt", solange noch nie eine Verbindung stand.                   */
String  kindName();

/* Tastenname der ERKANNTEN Bauart. Beide Fernbedienungen haben dieselben
 * sieben Tasten, nur sitzen die beiden unteren bei der Beauty-R1
 * uebereinander statt nebeneinander — die Beschriftung unterscheidet
 * sich, der Index nicht. Immer diese Funktion nehmen, nicht
 * tlpButtonName() direkt.                                                */
const char* buttonName(TlpButton button);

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
