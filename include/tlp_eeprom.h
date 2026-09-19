/* tlp_eeprom.h — die Belegung des EEPROM an einer Stelle.
 *
 * Vorher vergaben `src/main.cpp` und `src/tlp_ble.cpp` ihre Adressen
 * unabhaengig voneinander aus demselben 512-Byte-Block, jede Datei mit
 * eigener Definition von EEPROM_SIZE. `PASS_ADDR + 64` endete exakt auf
 * `TEST_DURATION_ADDR` — ein laengeres Passwortfeld haette still die
 * Nachbarschaft ueberschrieben, und nach dem naechsten Start waere die
 * Fernbedienung weg gewesen, ohne dass irgendwo etwas aufgefallen waere.
 *
 * Jetzt steht alles hier, jeder Block kennt seine Laenge, und die
 * static_asserts am Ende schlagen beim Uebersetzen zu, sobald sich zwei
 * Bereiche ueberlappen oder der Platz nicht reicht.
 *
 * ACHTUNG: Diese Adressen stehen auf den Geraeten im Feld. Bestehende
 * Bereiche nicht verschieben — neue nur hinter TLP_EE_NEXT_FREE anlegen.
 */
#pragma once
#include <stdint.h>

#define TLP_EE_SIZE            512

/* --- Netzwerk (main.cpp) ------------------------------------------------ */
#define TLP_EE_SSID            0
#define TLP_EE_SSID_LEN        32
#define TLP_EE_PASS            32
#define TLP_EE_PASS_LEN        64

/* --- Geraeteeinstellungen (main.cpp) ------------------------------------ */
#define TLP_EE_TEST_DURATION   96     /* 1 Byte, Sekunden               */
#define TLP_EE_SHUTOFF         97     /* 1 Byte, Minuten, 0 = nie       */
#define TLP_EE_MAGIC           101    /* 1 Byte, 0x42 = initialisiert   */
#define TLP_EE_MAGIC_VALUE     0x42

/* --- Fernbedienung (tlp_ble.cpp) ---------------------------------------- */
#define TLP_EE_RM_MAGIC        110    /* 1 Byte, 0x57                   */
#define TLP_EE_RM_MAGIC_VALUE  0x57
#define TLP_EE_RM_ENABLED      111
#define TLP_EE_RM_HAVEADDR     112
#define TLP_EE_RM_ADDRTYPE     113
#define TLP_EE_RM_MAC          114    /* 6 Byte                         */
#define TLP_EE_RM_MAP          120    /* 7 Byte, eine ID je Taste       */
#define TLP_EE_RM_NAME         128    /* 24 Byte                        */
#define TLP_EE_RM_NAME_LEN     24
/* Bauart der gekoppelten Fernbedienung (RemoteKind in tlp_ble.cpp).
 * Wird beim Verbinden aus der Report Map erkannt und hier festgehalten,
 * damit die Oberflaeche schon vor der ersten Verbindung die richtigen
 * Tastennamen zeigt. 0xFF aus dem Feld = noch nie erkannt.            */
#define TLP_EE_RM_KIND         152    /* 1 Byte                         */

/* Ab hier ist Platz fuer Neues. */
#define TLP_EE_NEXT_FREE       (TLP_EE_RM_KIND + 1)

/* --- Ueberlappungen faengt der Compiler ab ------------------------------ */
static_assert(TLP_EE_SSID + TLP_EE_SSID_LEN <= TLP_EE_PASS,
              "SSID-Block reicht in das Passwortfeld hinein");
static_assert(TLP_EE_PASS + TLP_EE_PASS_LEN <= TLP_EE_TEST_DURATION,
              "Passwortfeld reicht in die Geraeteeinstellungen hinein");
static_assert(TLP_EE_TEST_DURATION < TLP_EE_SHUTOFF,
              "Testdauer und Ruheabschaltung liegen uebereinander");
static_assert(TLP_EE_SHUTOFF < TLP_EE_MAGIC,
              "Ruheabschaltung reicht bis ins Magic-Byte");
static_assert(TLP_EE_MAGIC < TLP_EE_RM_MAGIC,
              "Geraeteeinstellungen reichen in den Block der Fernbedienung");
static_assert(TLP_EE_RM_MAC + 6 <= TLP_EE_RM_MAP,
              "MAC reicht in die Tastenbelegung hinein");
static_assert(TLP_EE_RM_MAP + 7 <= TLP_EE_RM_NAME,
              "Tastenbelegung reicht in den Geraetenamen hinein");
static_assert(TLP_EE_RM_NAME + TLP_EE_RM_NAME_LEN <= TLP_EE_RM_KIND,
              "Geraetename reicht in die Bauart hinein");
static_assert(TLP_EE_NEXT_FREE <= TLP_EE_SIZE,
              "Die Belegung passt nicht mehr in TLP_EE_SIZE");
