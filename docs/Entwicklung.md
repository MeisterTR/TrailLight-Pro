# Technik und Entwicklung

[← zurück zur Startseite](../README.md)

- [Aufbau der Software](#aufbau-der-software)
- [Bauen](#bauen)
- [Speicheraufteilung](#speicheraufteilung)
- [Tests ohne Hardware](#tests-ohne-hardware)
- [So werden die Tasten erkannt](#so-werden-die-tasten-erkannt)
- [Neue Fernbedienung einbauen](#neue-fernbedienung-einbauen)
- [Gespeicherte Einstellungen](#gespeicherte-einstellungen)
- [Speicherbedarf der Startseite](#speicherbedarf-der-startseite)
- [Release veröffentlichen](#release-veröffentlichen)

Zwei Themen haben eigene Seiten: [Weboberfläche ändern](../WEB-ASSETS.md) und [Installer-Seite einrichten](../INSTALLER-SETUP.md).

## Aufbau der Software

| Datei | Inhalt |
|---|---|
| [`src/main.cpp`](../src/main.cpp) | Ausgänge, Leistungsgrenze, Webserver, WLAN, LED, Tiefschlaf, Update |
| [`src/tlp_ble.cpp`](../src/tlp_ble.cpp) | Bluetooth: Suche, Verbindung, Kopplung, Tastenbelegung |
| [`include/tlp_remote.h`](../include/tlp_remote.h) | Tastenerkennung für die `BLE-M3` |
| [`include/beauty_remote.h`](../include/beauty_remote.h) | Tastenerkennung für die `Beauty-R1` |
| [`include/tlp_eeprom.h`](../include/tlp_eeprom.h) | Belegung des Einstellungsspeichers |
| [`web/`](../web) | Quellen der Weboberfläche, CSS und JavaScript |
| [`data/`](../data) | Dateisystem, enthält nur noch das Logo |
| [`test/`](../test) | Tests der Tastenerkennung für den PC |
| [`tools/`](../tools) | Hilfsskripte für Weboberfläche, Release-Text und Installer |

Zwei Regeln halten das Ganze stabil:

- **Webserver und Bluetooth blockieren nie.** Beide laufen in eigenen Tasks. Sie merken sich nur, was zu tun ist, die Arbeit erledigt `loop()`. Einzige Ausnahme ist das Schreiben eines Updates.
- **Geschaltet wird an einer Stelle.** Weboberfläche und Fernbedienung gehen beide durch `applyStateMask()`. Dort sitzt auch die Leistungsgrenze.

## Bauen

Mit [PlatformIO](https://platformio.org/), als Erweiterung für VS Code oder auf der Kommandozeile:

```powershell
pio run
```

```powershell
pio run -t upload
```

```powershell
pio run -t uploadfs
```

```powershell
pio device monitor
```

`upload` überträgt die Firmware, `uploadfs` das Dateisystem mit dem Logo. Der Monitor zeigt das Protokoll mit 115200 Baud.

Die Versionen in [`platformio.ini`](../platformio.ini) sind mit Absicht festgelegt:

- **`espressif32@6.9.0`** (Arduino 2.0.17) passt zu NimBLE-Arduino 1.4. Ab Version 7 brauchst du NimBLE 2, und dort sind viele Funktionen umbenannt. Der Code hier übersetzt damit nicht.
- **`min_spiffs.csv`** teilt den Speicher so auf, dass Updates über WLAN möglich sind, siehe nächster Abschnitt.

## Speicheraufteilung

Der ESP32 hat 4 MB Flash:

| Bereich | Größe | Zweck |
|---|---|---|
| zwei Plätze für die Firmware | je 1,9 MB | Ein Update landet immer im freien Platz. Erst wenn es vollständig ist, wird umgeschaltet |
| Dateisystem (SPIFFS) | 128 KB | nur das Logo |

Die Firmware belegt gut 60 % ihres Platzes. Weil im Dateisystem kaum Raum ist, stecken CSS und JavaScript gepackt in der Firmware.

Die Aufteilung selbst lässt sich nicht über WLAN ändern, dafür braucht es einmal das Kabel. WLAN-Daten, Kopplung und Tastenbelegung bleiben dabei erhalten.

## Tests ohne Hardware

Die Tastenerkennung ist vom Bluetooth getrennt und läuft auch am PC:

```powershell
pio test -e native
```

Dafür muss `g++` installiert sein. Bei jedem Push laufen die Tests außerdem in GitHub Actions.

Beide Testreihen spielen aufgezeichnete Signale aller sieben Tasten ab. Dazu kommen die Fälle, die früher schiefgingen:

- **`BLE-M3`:** Gehen Bewegungsdaten verloren, darf nichts schalten. Bleibt das Loslassen aus, muss der Tastendruck nach kurzer Zeit verfallen.
- **`Beauty-R1`:** Zwei Tasten senden denselben Anfang und müssen trotzdem auseinandergehalten werden. Die untere Taste sendet abwechselnd zwei Codes, beide müssen dieselbe Taste ergeben.

## So werden die Tasten erkannt

Beide Fernbedienungen tun so, als wären sie Eingabegeräte fürs Handy. Kein Tastendruck ist ein einzelnes Signal.

**`BLE-M3`** meldet sich als Maus. Jede Taste ist ein Block aus etwa einem Dutzend Meldungen: Maustaste drücken, dreimal bewegen, loslassen.

- Das Steuerkreuz ist gespiegelt, „hoch“ bewegt die Maus nach unten.
- Mitte und untere linke Taste senden denselben Klick. Der Unterschied steckt in der Bewegung direkt davor.

**`Beauty-R1`** meldet sich als Touchpad. Jede Taste ist eine fest eingebaute Wischgeste in acht Schritten.

- Auch hier ist das Steuerkreuz gespiegelt.
- Die untere Taste sendet abwechselnd „lauter“ und „leiser“.
- Die obere der beiden unteren Tasten hat kein eigenes Signal. Sie sendet nur den Anfang, den auch die untere sendet. Kommt danach 300 ms lang nichts mehr, war sie es.

Bei beiden liest die erste Meldung nach dem Verbinden nur den Ausgangszustand ein. Deshalb wird der erste Druck auf die untere rechte Taste (Beauty-R1: untere) verschluckt.

## Neue Fernbedienung einbauen

Beim Verbinden vergleicht die Firmware die Selbstbeschreibung der Fernbedienung (HID Report Map) mit den bekannten Modellen. Passt keines, schaltet sie absichtlich nichts, und im Protokoll steht „Bauart der Fernbedienung nicht erkannt“.

Für ein neues Modell brauchst du:

1. **Die Rohdaten.** Mit diesem Schalter schreibt die Firmware jede empfangene Meldung ins Protokoll:

   ```powershell
   $env:PLATFORMIO_BUILD_FLAGS="-D TLP_BLE_LOG_REPORTS=1"; pio run -t upload -t monitor
   ```

   Eine unbekannte Fernbedienung wird nicht abonniert. Zum Aufzeichnen brauchst du bei ihr zusätzlich einen Bluetooth-Sniffer.
2. **Eine Erkennung** nach dem Muster von [`include/beauty_remote.h`](../include/beauty_remote.h), dazu einen Test mit den aufgezeichneten Daten.
3. **Die Signatur**, die ersten acht Bytes der Report Map, neben `SIG_TLP` und `SIG_BEAUTY` in [`src/tlp_ble.cpp`](../src/tlp_ble.cpp).

Fernbedienungen mit klassischem Bluetooth statt Bluetooth Low Energy funktionieren nicht. Im Protokoll steht dann „kein HID-Service“.

## Gespeicherte Einstellungen

512 Byte, festgelegt in [`include/tlp_eeprom.h`](../include/tlp_eeprom.h):

| Adresse | Inhalt |
|---|---|
| 0 bis 31 | WLAN-Name |
| 32 bis 95 | WLAN-Passwort |
| 96 | Dauer des Testlaufs in Sekunden |
| 97 | Ruheabschaltung in Minuten |
| 101 | Kennung `0x42`, Speicher ist eingerichtet |
| 110 | Kennung `0x57`, Bereich der Fernbedienung ist eingerichtet |
| 111 bis 113 | Fernbedienung aktiv, Gerät gesetzt, Adresstyp |
| 114 bis 119 | Adresse der Fernbedienung |
| 120 bis 126 | Tastenbelegung |
| 128 bis 151 | Name der Fernbedienung |
| 152 | erkanntes Modell |

- Bestehende Adressen nicht verschieben, sonst verlieren vorhandene Geräte beim Update ihre Einstellungen. Neues kommt hinten dran.
- Dasselbe gilt für die Aktionen in `remoteActions[]`: Gespeichert ist ihre Nummer. Also nur anhängen, nie umsortieren.
- Die Bluetooth-Kopplung selbst liegt in einem eigenen Bereich. Ganz leer wird alles nur, wenn du den Flash löschst.

## Speicherbedarf der Startseite

Die Startseite wird für jeden Aufruf neu zusammengesetzt und braucht knapp 11 KB am Stück. `PAGE_RESERVE` in [`src/main.cpp`](../src/main.cpp) muss immer darüber liegen. Wächst die Seite, wächst dieser Wert mit.

Zwei Browser gleichzeitig sind kein Problem. Bei rund zehn gleichzeitigen Aufrufen wird der Speicher knapp, dann antwortet das Gerät mit Status 503.

## Release veröffentlichen

Die Versionsnummer `FW_VERSION` in [`src/main.cpp`](../src/main.cpp) entscheidet. Endet sie auf einen runden Zehner, entsteht beim nächsten Push auf `main` ein Release:

| `FW_VERSION` | beim Push |
|---|---|
| `2026.09.0338` | nur Bauen und Testen |
| `2026.09.0340` | **Release** |
| `2026.09.0341` | nur Bauen und Testen |

Den Rest erledigt [`release.yml`](../.github/workflows/release.yml):

1. Version lesen. Gibt es das Release schon, passiert nichts weiter.
2. Tests laufen lassen, Firmware und Dateisystem bauen.
3. Text aus der Git-Historie erzeugen, Tag und Release anlegen, die Dateien anhängen.
4. Die neue Version auf der [Installer-Seite](https://meistertr.github.io/TrailLight-Pro-installer/) bereitstellen.

Eine Zwischenversion veröffentlichst du von Hand: **Actions → Release veröffentlichen → Run workflow**. Dort kannst du auch eine Überschrift eintragen oder erst einen Entwurf anlegen.

Den Text kannst du vorher ansehen:

```powershell
python tools/release_notes.py
```

Er sagt auch, wie die Version aufs Gerät kommt. Hat sich die Speicheraufteilung geändert, steht dort, dass einmal das Kabel nötig ist.

> [!IMPORTANT]
> Jede Nummer nur einmal vergeben. Die Weboberfläche vergleicht nur die Nummern. Zwei verschiedene Stände unter derselben Nummer kann sie nicht unterscheiden.
