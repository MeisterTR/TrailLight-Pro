# TrailLight Pro

Prüfgerät für Anhängerbeleuchtung auf ESP32-Basis. Sieben Relaisausgänge,
bedienbar über eine Weboberfläche am Handy und über eine BLE-Fernbedienung.
Mit Leistungsüberwachung, automatischem Lastabwurf und Tiefschlaf zum
Akkuschutz.

| Ruhezustand | Schlusslichter, Blinker links und Rückfahr an |
|---|---|
| ![Weboberfläche im Ruhezustand](docs/ui-ruhe.png) | ![Weboberfläche mit eingeschalteten Leuchten](docs/ui-aktiv.png) |

Jede Leuchte in ihrer realen Lichtfarbe: eingeschaltet wird die Fläche voll
ausgefüllt, ausgeschaltet bleibt nur die farbige Kante. Rechts die amtliche
Kennzeichnung, links eine LED, die den Zustand auch aus dem Augenwinkel zeigt.

---

## Inhalt

- [Was das Gerät kann](#was-das-gerät-kann)
- [Hardware](#hardware)
- [Aufbau der Hardware](docs/HARDWARE.md)
- [Schnellstart](#schnellstart)
- [Ersteinrichtung](#ersteinrichtung)
- [Weboberfläche](#weboberfläche)
- [Fernbedienung](#fernbedienung)
- [Leistungsgrenze und Lastabwurf](#leistungsgrenze-und-lastabwurf)
- [Akkuschutz: Ruheabschaltung](#akkuschutz-ruheabschaltung)
- [Firmware aktualisieren](#firmware-aktualisieren)
- [Netzwerk](#netzwerk)
- [Status-LED](#status-led)
- [HTTP-Schnittstelle](#http-schnittstelle)
- [Konfigurationsspeicher](#konfigurationsspeicher)
- [Projektaufbau](#projektaufbau)
- [Bauen und Flashen](#bauen-und-flashen)
- [Release veröffentlichen](#release-veröffentlichen)
- [Test ohne Hardware](#test-ohne-hardware)
- [Fehlersuche](#fehlersuche)
- [Bekannte Grenzen](#bekannte-grenzen)

---

## Was das Gerät kann

| | |
|---|---|
| **Sieben Ausgänge** | Schlusslicht L/R, Blinker L/R, Bremslicht, Nebelschlussleuchte, Rückfahrscheinwerfer |
| **Bedienung** | Weboberfläche (Handy, Tablet, PC) und BLE-Fernbedienung |
| **Testlauf** | schaltet alle Leuchten nacheinander durch, Dauer einstellbar |
| **Leistungsgrenze** | 60 W; wird sie gerissen, fällt das am längsten brennende Licht ab |
| **Akkuschutz** | Tiefschlaf nach einstellbarer Ruhezeit (Standard 10 Minuten) |
| **Netzwerk** | verbindet sich ins WLAN, fällt sonst auf einen eigenen Access Point zurück |
| **Oberfläche** | dunkles Thema, jede Leuchte in ihrer realen Lichtfarbe, ohne externe Abhängigkeiten |

---

## Hardware

**Steuerung:** ESP32 (entwickelt auf `lolin32`, läuft ebenso auf `esp32dev`),
4 MB Flash.

> Wie die Platine umgebaut, der Spannungsteiler eingelötet und der Kabelbaum
> auf die 13-polige Steckdose gelegt wird, steht Schritt für Schritt in
> **[docs/HARDWARE.md](docs/HARDWARE.md)** — mit Fotos und den Messwerten zur
> Kontrolle.

### Ausgänge

Alle Ausgänge sind **aktiv HIGH**. Die Wattangaben dienen der
Leistungsüberwachung und müssen zu den tatsächlich angeschlossenen Leuchten
passen — sie stehen in `outputPins[]` in [`src/main.cpp`](src/main.cpp).

| # | GPIO | Leuchte | Leistung | Kennzeichnung |
|---|---|---|---|---|
| 0 | 32 | Schlusslicht links | 10 W | L |
| 1 | 33 | Schlusslicht rechts | 10 W | R |
| 2 | 25 | Blinker links | 21 W | L |
| 3 | 26 | Blinker rechts | 21 W | R |
| 4 | 12 | Bremslicht | 42 W | S1 |
| 5 | 27 | Nebelschlussleuchte | 21 W | F |
| 6 | 14 | Rückfahrscheinwerfer | 16 W | AR |

Die Kennzeichnungen sind die amtlichen Kürzel und stehen als Badge auf jeder
Schaltfläche: **S1** Bremsleuchte, **F** Nebelschlussleuchte,
**AR** Rückfahrscheinwerfer.

> **GPIO 12 ist ein Strapping-Pin** (MTDI). Liegt er beim Einschalten auf
> HIGH, wählt der ESP32 die falsche Flash-Spannung und bootet unter Umständen
> nicht. Die Relaisplatine muss diesen Pin beim Start also sicher auf LOW
> ziehen.

### Weitere Anschlüsse

| Funktion | GPIO | Bemerkung |
|---|---|---|
| Akkumessung | 34 | ADC1, 12 Bit; Anzeige rechnet `Spannung × 6` (Spannungsteiler) |
| Status-LED | 2 | PWM, fest auf 20 % Helligkeit |

Die Akku-Kennlinie steht als `VOLTAGE_MIN` / `VOLTAGE_MAX` in
[`src/main.cpp`](src/main.cpp) und ist auf deinen Teiler anzupassen.

> ⚠️ Der verbaute Teiler (47 kΩ / 10 kΩ) hat den Faktor **5,7**, die Anzeige
> rechnet aber mit **6** — sie liegt damit rund 5 % zu hoch. Rechnung und
> beide Lösungswege stehen in
> [docs/HARDWARE.md](docs/HARDWARE.md#teilerfaktor-57-gegen-6).

---

## Schnellstart

Voraussetzung: [PlatformIO](https://platformio.org/).

```bash
git clone https://github.com/MeisterTR/TL1.git
cd TL1
pio run -t upload          # Firmware
pio run -t uploadfs        # Dateisystem -- NICHT vergessen
```

> **Beides ist nötig — aber nur beim ersten Mal.** Im Dateisystem liegt
> seit dem Asset-Umbau nur noch `logo-192.png`; CSS und JavaScript sind in
> die Firmware einkompiliert (siehe [WEB-ASSETS.md](WEB-ASSETS.md)). Ohne
> `uploadfs` läuft die Oberfläche also, es fehlt bloß das Logo — und das
> Dateisystem bleibt unformatiert, was die Status-LED auf Fehler setzt.
>
> Spätere Aktualisierungen brauchen **gar kein Kabel** mehr, siehe
> [Firmware aktualisieren](#firmware-aktualisieren).

CSS und JavaScript werden **gzip-komprimiert aus dem Flash** ausgeliefert.
Bearbeitet wird `web/`, daraus erzeugt
[`tools/gzip_assets.py`](tools/gzip_assets.py) vor jedem Build den Header
`include/web_assets.h`, den der Compiler einbaut. Das Dateisystem ist daran
nicht beteiligt — Einzelheiten in [WEB-ASSETS.md](WEB-ASSETS.md).

Den seriellen Port stellst du in [`platformio.ini`](platformio.ini) ein oder
gibst ihn mit `--upload-port COM7` direkt an.

---

## Ersteinrichtung

1. **Gerät einschalten.** Ohne gespeicherte WLAN-Daten startet es einen
   eigenen Access Point.

   | | |
   |---|---|
   | SSID | `TrailLightPro` |
   | Passwort | `12345678` |
   | Adresse | `http://192.168.4.1` |

2. **Verbinden und Oberfläche öffnen.** Im AP-Betrieb gibt es keine
   Internetverbindung — das ist normal, die Seite kommt vom Gerät selbst.

3. **WLAN eintragen** über ⚙️ → *WiFi-Netzwerke suchen* → Netz auswählen →
   Passwort eingeben → *Einstellungen speichern*. Das Gerät startet neu und
   ist danach unter `http://traillightpro.local` erreichbar.

4. **Fernbedienung koppeln**, siehe [unten](#fernbedienung).

Schlägt die WLAN-Anmeldung fehl, geht das Gerät nach zehn Sekunden dauerhaft
in den AP-Betrieb zurück — du kommst also immer wieder an die Einstellungen.

---

## Weboberfläche

Eine einzelne Seite, ausgelegt auf Bedienung mit dem Daumen bei Tageslicht.

- **Jede Leuchte in ihrer Lichtfarbe.** Eingeschaltet wird die Fläche voll
  ausgefüllt und bekommt einen Leuchtkranz; der Ruhezustand ist dunkel. Das
  Bremslicht ist heller als das Schlusslicht, die Nebelschlussleuchte
  zusätzlich schraffiert, damit sie sich nicht allein über den Rotton von den
  anderen roten Leuchten unterscheidet.
- **Der Blinker blinkt bewusst nicht.** Die Ausgänge sind reine Relais, die
  Firmware erzeugt keinen Blinktakt. Eine blinkende Fläche würde einen
  Zustand behaupten, den das Gerät nicht hat.
- **Testlauf** schaltet alle sieben nacheinander durch. Der Fortschritt läuft
  als Füllung im Knopf selbst, der währenddessen zum Stopp-Knopf wird.
- **Vollbild.** Das Symbol links vom Zahnrad blendet die Adresszeile aus. Der
  Wunsch wird gemerkt: beim nächsten Start genügt ein Tipp irgendwo auf der
  Seite. *(Warum kein „richtiges" PWA-Vollbild: siehe
  [Bekannte Grenzen](#bekannte-grenzen).)*
- **Der Zustand wird alle drei Sekunden nachgezogen**, damit Schaltvorgänge
  der Fernbedienung auch am Handy sichtbar werden.

Die Oberfläche lädt **nichts aus dem Internet** — keine Schriftart, kein
Icon-Paket, kein Framework. Sinnvoll für ein Gerät, das meistens ohne
Internetverbindung betrieben wird.

### Einstellungen

Hinter dem Zahnrad liegt alles Konfigurierbare, auf vier Reiter verteilt:

| Reiter | Inhalt |
|---|---|
| **Gerät** | Testdauer des Testlaufs, Ruhe-Abschaltung |
| **Verbindung** | WLAN suchen, SSID und Passwort |
| **Fernbedienung** | Koppeln, Status, Tastenbelegung |
| **Update** | Version, Erstellungsdatum, Abgleich mit der veröffentlichten Fassung, Datei hochladen |

<p align="center">
  <img src="docs/ui-einstellungen.png" width="380"
       alt="Einstellungsdialog mit den vier Reitern Gerät, Verbindung, Fernbedienung und Update">
</p>

Der Dialog hat eine **feste Höhe** (`min(88vh, 640px)`). Kopfzeile,
Statuszeile, Reiterleiste und der Knopf unten stehen still; nur der mittlere
Teil scrollt. Vorher wuchs der Kasten mit dem Inhalt — *Gerät* war kurz,
*Fernbedienung* dreimal so lang, und der Speichern-Knopf sprang beim
Reiterwechsel quer über den Schirm. Der Preis ist sichtbarer Leerraum auf
den kurzen Reitern; die Zahl steht als eine Stelle in `web/style.min.css`.

Der Knopf unten gehört allen vier Reitern: `showTab()` setzt Beschriftung und
Wirkung. Auf *Gerät* und *Verbindung* schreibt er immer **alle vier Werte**
beider Reiter, egal welcher gerade offen ist — die Felder der ausgeblendeten
Bereiche bleiben im Dokument. Auf *Update* bleibt er gesperrt, bis eine Datei
gewählt ist.

Der Akku zeigt hier `19.80V`, obwohl nichts angeschlossen ist. Die Aufnahme
entstand an einem nackten Dev-Board, an dem GPIO 34 ohne Spannungsteiler in
der Luft hängt; der Messwert driftet entsprechend.

---

## Fernbedienung

Unterstützt werden **zwei Bauarten** von BLE-Fernbedienungen, beide mit
sieben Tasten und derselben Bedienung — innen sind sie grundverschieden:

| Bauart | meldet sich als | Kanäle | erkannt an |
|---|---|---|---|
| **TrailLightPro** (`BLE-M3`) | HID-Maus, relative Bewegung | 3, 4, 5 | Report Map 139 B, `05 0C 09 01 …` |
| **Beauty-R1** | HID-Digitizer (Touchpad), absolute Koordinaten | 3, 6 | Report Map 118 B, `05 0D 09 01 …` |

Welche angesteckt ist, entscheidet **das Gerät selbst**: beim Verbinden liest
es die HID Report Map und vergleicht sie mit beiden Signaturen. Einzustellen
gibt es dafür nichts. Passt keine der beiden, werden **keine** Kanäle
abonniert — lieber nichts schalten als die falschen Tasten. Die erkannte
Bauart steht danach in der Oberfläche hinter der Geräteadresse und
überdauert im EEPROM auch Neustarts.

### Koppeln

⚙️ → Abschnitt *Fernbedienung* → **Suchen**. Die Remote muss dabei wach, im
Pairing-Modus und **nicht mit einem Handy verbunden** sein. Gerät auswählen,
Häkchen bei *Fernbedienung aktiv*, dann **Fernbedienung speichern**.

> Die Beauty-R1 schläft ein und wirbt dann nicht mehr. Vor dem **Suchen**
> einmal eine Taste drücken, sonst taucht sie in der Liste gar nicht auf.

Danach verbindet sich das Gerät selbstständig und nach jedem Neustart wieder.
Adresse, Belegung und Kopplung überstehen Stromausfall und Firmware-Update.

### Tastenbelegung

Jede der sieben Tasten ist frei belegbar. Voreinstellung:

| Taste TrailLightPro | Taste Beauty-R1 | Aktion |
|---|---|---|
| hoch | hoch | Schlusslichter ein |
| unten | unten | Schlusslichter aus |
| links | links | Blinker links |
| rechts | rechts | Blinker rechts |
| Mitte | Mitte | Bremslicht |
| untere Taste links | untere Taste oben | Nebelschlussleuchte |
| untere Taste rechts | untere Taste unten | Rückfahrscheinwerfer |

Beide Bauarten teilen sich **eine** Belegung: die Tasten sitzen an denselben
Plätzen, nur stehen die beiden unteren bei der Beauty-R1 übereinander statt
nebeneinander. Wer die Fernbedienung tauscht, behält seine Belegung — die
Beschriftung in der Oberfläche wechselt mit, sobald die neue Remote das
erste Mal verbunden war.

Zur Auswahl stehen 13 Aktionen: jede Leuchte einzeln umschalten,
*Schlusslichter* als Paar (umschalten / ein / aus), *Warnblinker*,
*Alles aus* und *keine Funktion*.

> Die Aktions-IDs stehen im EEPROM. Beim Erweitern der Tabelle
> `remoteActions[]` also **hinten anhängen und nichts umnummerieren**, sonst
> ändert sich die Belegung gespeicherter Geräte.

### Wie die Erkennung arbeitet

Kein Tastendruck ist ein einzelner Report. Jede Bauart hat ihre eigene
Zustandsmaschine, beide bewusst frei von BLE und Hardware und damit ohne
Gerät testbar — siehe [Test ohne Hardware](#test-ohne-hardware).

**TrailLightPro** — [`include/tlp_remote.h`](include/tlp_remote.h): ein Block
aus rund einem Dutzend Reports. Maustaste 1 zieht an, dreimal folgt Bewegung,
dann lässt sie los.

- **Das Steuerkreuz ist gespiegelt.** „hoch" sendet Y = +80, in
  HID-Mauskoordinaten also nach unten. Beide Achsen werden invertiert.
- **Mitte und untere linke Taste sind auf ihrem eigenen Kanal nicht
  unterscheidbar** — beide senden denselben kurzen Klick. Der Unterschied
  steckt im Bewegungs-Frame unmittelbar davor (`AA 70 F8` für die untere
  linke).

**Beauty-R1** — [`include/beauty_remote.h`](include/beauty_remote.h): jeder
Tastendruck ist eine fest einprogrammierte Wischgeste auf einem Touchpad,
acht Schritte im 12-ms-Takt mit absoluten Koordinaten. Richtung ist das
Vorzeichen der Strecke, die Mitte ein Tipp an einer festen Stelle.

- **Das Steuerkreuz ist wieder gespiegelt**, diesmal mit absoluten Werten:
  „hoch" lässt Y wachsen, „links" lässt X wachsen.
- **Die untere Taste sendet abwechselnd Vol− und Vol+.** Das ist eine Taste
  mit zwei Codes — beide Bits zeigen auf dieselbe Taste. Wer sie trennt,
  baut sich zwei Tasten, die es nicht gibt.
- **Die obere der beiden unteren Tasten hat gar keinen Code.** Sie meldet nur
  einen Hover-Frame an einer festen Stelle, und den sendet die untere Taste
  auch. Erkannt wird sie deshalb negativ: Hover, und danach kommt
  **300 ms** lang nichts mehr. Das ist die einzige Taste mit spürbarer
  Verzögerung, und sie braucht den regelmäßigen `tick()` aus dem `loop()`.

Beiden gemeinsam: Der **erste Druck der unteren rechten bzw. unteren Taste
nach einem Verbindungsaufbau wird verschluckt**. Der erste Report auf diesem
Kanal liest nur den Ausgangszustand ein — sonst löst eine beim Verbinden
gehaltene Taste einen Druck aus, den nie jemand gemacht hat.

---

## Leistungsgrenze und Lastabwurf

Die Summe aller eingeschalteten Leuchten ist auf **60 W** begrenzt
(`MAX_TOTAL_POWER`). Würde ein Schaltvorgang die Grenze reißen, wird er nicht
abgelehnt — stattdessen **fällt das am längsten brennende Licht ab**, so oft,
bis es wieder passt. Die gerade angeforderte Leuchte ist davon ausgenommen,
sonst würde der Tastendruck sich selbst rückgängig machen.

Beispiel: Bremslicht (42 W) brennt, die Schlusslichter (2 × 10 W) kommen
dazu. 62 W wären zu viel, also fällt das Bremslicht ab — übrig bleiben 20 W.

Weboberfläche und Fernbedienung gehen durch dieselbe Funktion
(`applyStateMask()`), die Grenze gilt also für beide Wege gleichermaßen. Im
Webinterface wird der Abwurf eingeblendet, im Serial-Log protokolliert.

> Praktische Folge: **Bremslicht und Nebelschlussleuchte können nie
> gleichzeitig an sein** (42 + 21 = 63 W). Passt das nicht zu deiner
> Stromversorgung, ist `MAX_TOTAL_POWER` der Stellhebel.

---

## Akkuschutz: Ruheabschaltung

Das Gerät hat einen externen Ein/Aus-Schalter. Wird das Ausschalten
vergessen, sind die Lampen zwar längst aus — der ESP32 selbst zieht mit WLAN
und BLE aber weiter rund 0,4–0,8 W. Über ein Wochenende reicht das, um einen
Akku zu leeren.

Deshalb geht das Gerät nach einer einstellbaren Ruhezeit in den **Tiefschlaf**
(`esp_deep_sleep_start()`).

| | |
|---|---|
| Standard | 10 Minuten |
| Einstellbar | 0–120 Minuten, `0` = nie |
| Wo | ⚙️ → *Ruhe-Abschaltung (Min., 0 = nie)* |

**Geweckt wird über den externen Schalter** — aus und wieder ein. Eine
Weckquelle ist bewusst nicht gesetzt.

Gemessen wird ab der letzten **bewussten Handlung**: Schalten im
Webinterface, Tastendruck auf der Fernbedienung, Testlauf oder Speichern. Das
Statuspolling einer offenen Seite zählt absichtlich nicht mit — sonst hielte
ein vergessenes Handy in der Hosentasche das Gerät endlos wach.

Vor dem Einschlafen fallen alle Ausgänge ab und ihre Pegel werden per
`gpio_hold_en()` festgehalten. Ohne das gingen die Pins hochohmig, und bei
aktiv-HIGH-Relais entschiede die Beschaltung der Platine, ob eine Lampe
anzieht — ein schlafendes Gerät mit brennendem Bremslicht wäre das Gegenteil
von Akkuschutz. Drei kurze Blinkzeichen der Status-LED zeigen den Übergang an.

---

## Firmware aktualisieren

Nach dem ersten Flashen über Kabel braucht es keines mehr. Der Weg ist
derselbe wie bei einer Homematic CCU3: Datei holen, Datei hochladen.

1. **`firmware.bin` besorgen** — auf <https://tlp.i-rensen.de/> Version
   wählen und **firmware.bin laden**, oder selbst bauen (`pio run`, liegt
   danach unter `.pio/build/lolin32/firmware.bin`). Der Download trägt die
   Versionsnummer im Dateinamen, damit im Download-Ordner nicht mehrere
   gleichnamige Dateien liegen.

   Herunterladen geht in **jedem** Browser, auch auf dem Handy — anders
   als das Flashen über Kabel, das Web Serial braucht und nur in Chrome
   und Edge am Rechner läuft.
2. **⚙️ → Reiter *Update*.** Dort stehen installierte Version und
   Erstellungsdatum, darunter der Abgleich mit der zuletzt
   veröffentlichten Fassung samt Download-Link. Im AP-Modus entfällt der
   Abgleich — das Gerät spannt das Netz dann selbst auf und kommt nicht
   ins Internet.
3. **Datei wählen, *Aktualisierung starten*.** Ein Balken zeigt den
   Fortschritt; rund 1,2 MB brauchen über WLAN etwa 15 Sekunden.
4. Das Gerät schreibt, schaltet alle Ausgänge ab und startet neu. Die Seite
   lädt sich nach 15 Sekunden von selbst neu.

Das Gerät lädt **nichts selbst** aus dem Netz. Dafür bräuchte es
TLS-Wurzelzertifikate im Flash, und die laufen ab — dann ließe sich das
Gerät irgendwann nicht mehr aktualisieren, ausgerechnet über den Weg, der
das verhindern soll. Die Versionsliste liest die Oberfläche im Browser des
Benutzers, nicht die Firmware.

### Was dabei schiefgehen kann

| Meldung | Bedeutung |
|---|---|
| *Das ist kein ESP32-Image (Kennbyte 0xE9 fehlt)* | falsche Datei gewählt, etwa `spiffs.bin` |
| *Kein zweiter App-Slot* | Partitionstabelle ohne OTA, siehe [Bauen und Flashen](#bauen-und-flashen) |
| *Verbindung während der Übertragung abgebrochen* | WLAN weg; das alte Abbild läuft unverändert weiter |

**Ein fehlgeschlagenes Update kann das Gerät nicht unbrauchbar machen.** Das
neue Abbild geht immer in den gerade nicht laufenden Slot; umgeschaltet wird
erst, wenn es vollständig geschrieben und geprüft ist. Bricht etwas ab,
startet das Gerät wieder mit der alten Firmware.

**Die Konfiguration bleibt.** WLAN-Zugang, BLE-Kopplung und Tastenbelegung
liegen im NVS, den OTA nicht anfasst.

> **Kein Zugriffsschutz.** Wer im selben Netz ist, kann Firmware aufspielen —
> so wie er auch schon die Relais schalten und die WLAN-Daten ändern kann.
> Siehe [Bekannte Grenzen](#bekannte-grenzen).

---

## Netzwerk

Beim Start versucht das Gerät zehn Sekunden lang, sich mit den gespeicherten
Zugangsdaten zu verbinden.

**Klappt es:** Station aktiv, erreichbar unter `http://traillightpro.local`
(mDNS) oder der vom Router vergebenen Adresse.

**Klappt es nicht:** Die Station wird **abgeschaltet** und das Gerät geht in
den reinen AP-Betrieb auf Kanal 1.

Dass die Station dabei wirklich stillgelegt wird, ist kein Detail: ESP32 hat
nur eine Antenne, SoftAP und Station müssen denselben Kanal benutzen. Liefe
die Station mit Auto-Reconnect weiter, hüpfte sie über alle Kanäle und risse
den AP mit — `softAP()` meldet dann Erfolg, erreichbar ist aber nichts.

Aus demselben Grund liegen die Zugangsdaten **nur** im EEPROM dieses
Projekts; `WiFi.persistent(false)` verhindert, dass der ESP32 eine zweite
Kopie im NVS anlegt und damit auf eigene Faust gegen ein falsches Netz läuft.

Der WLAN-Scan läuft asynchron **bei stehendem AP**. Würde er den AP
abschalten, verlöre das anfragende Handy genau die Verbindung, über die es
die Antwort erwartet.

---

## Status-LED

GPIO 2, Muster nach Priorität:

| Muster | Bedeutung |
|---|---|
| 1 s an / 1 s aus | Fehler |
| schnell (150 ms) | Akku unter 10 % |
| lang–kurz | Akku unter 20 % |
| Doppelpuls | AP-Modus |
| mittelschnell | verbindet sich |
| kurzer Ping alle 2 s | WLAN verbunden |
| langsam | Startvorgang |
| 3 × kurz, dann aus | geht in den Tiefschlaf |

---

## HTTP-Schnittstelle

Alle Antworten sind JSON, sofern nicht anders vermerkt.

### Schalten und Zustand

| Methode | Pfad | Beschreibung |
|---|---|---|
| `GET` | `/` | Weboberfläche (HTML) |
| `GET` | `/toggle?pin=N[&state=0\|1]` | Ausgang schalten. Ohne `state` wird umgeschaltet |
| `GET` | `/status` | Array mit sieben Werten, `1` = an |
| `GET` | `/battery` | `{"percent":…,"voltage":…,"mode":"ap"\|"wifi"}` |

Antwort von `/toggle`:

```json
{ "status": "success", "state": 1, "power": 52, "shed": "Bremslicht" }
```

`shed` nennt die Leuchten, die dem Lastabwurf zum Opfer fielen — leer, wenn
keine. Passt der Wunsch auch nach dem Abwurf nicht:

```json
{ "status": "error", "message": "Leistungsgrenze überschritten", "currentPower": 84 }
```

### Einstellungen

| Methode | Pfad | Felder |
|---|---|---|
| `POST` | `/saveall` | `duration`, `shutoff` *(optional)*, `ssid`, `password` |
| `GET` | `/scanwifi` | startet asynchronen Scan bzw. liefert das Ergebnis |

`/scanwifi` antwortet mit `{"scanning":true,"networks":[]}`, solange gesucht
wird, danach mit der Liste. Der Aufrufer fragt also wiederholt ab.

Ändern sich die WLAN-Daten, startet das Gerät nach dem Speichern neu
(`"restart": true`).

### Fernbedienung

| Methode | Pfad | Beschreibung |
|---|---|---|
| `GET` | `/remote/config` | Zustand, Gerät, Tasten, verfügbare Aktionen |
| `POST` | `/remote/save` | `enabled`, `mac`, `type`, `name`, `map` (7 IDs, kommagetrennt) |
| `POST` | `/remote/scan` | Suche starten |
| `GET` | `/remote/scan` | `{"scanning":…,"devices":[…]}` |
| `POST` | `/remote/action` | `do=connect\|disconnect\|forget` |

`/remote/config` liefert unter anderem `status`, `connected`, `lastButton`,
`lastAge`, `lastNote`, `kind` sowie die Listen `buttons` und `actions` — die
Oberfläche baut den Einstellungsbereich vollständig daraus, damit die
Tastentabelle nicht doppelt gepflegt werden muss. `kind` ist die erkannte
Bauart (`TrailLightPro`, `Beauty-R1` oder `unbekannt`); die Namen in
`buttons` richten sich danach.

### Firmware

| Weg | Methode | Zweck |
|---|---|---|
| `/update/info` | GET | installierte Version, Erstellungsdatum, Größe des App-Slots, ob OTA möglich ist, AP-Modus, letzter Fehler |
| `/update` | POST | `multipart/form-data` mit der `firmware.bin`; antwortet `{"ok":true}` und startet danach neu |

### Statische Dateien

`/style.css` und `/script.js` kommen gzip-gepackt aus der Firmware,
`/logo-192.png` aus dem SPIFFS, `/manifest.json` und `/sw.js` erzeugt der
Code zur Laufzeit.

---

## Konfigurationsspeicher

EEPROM-Emulation, 512 Byte.

| Adresse | Inhalt |
|---|---|
| 0–31 | WLAN-SSID |
| 32–95 | WLAN-Passwort |
| 96 | Testdauer in Sekunden (1–10) |
| 97 | Ruhezeit bis Tiefschlaf in Minuten (0–120) |
| 101 | Magic `0x42` — Erstinitialisierung |
| 110 | Magic `0x57` — Fernbedienung |
| 111–113 | aktiv, Gerät gesetzt, Adresstyp |
| 114–119 | MAC der Fernbedienung |
| 120–126 | Tastenbelegung, sieben Aktions-IDs |
| 128–151 | Gerätename |
| 152 | Bauart der Fernbedienung (0 unbekannt, 1 TrailLightPro, 2 Beauty-R1) |

Der Bereich der Fernbedienung hat ein eigenes Magic und initialisiert sich
selbst — Bestandsgeräte brauchen keine Migration. Dasselbe gilt für die
Ruhezeit: ein unbeschriebenes `0xFF` wird als Standard gelesen, während `0`
eine gültige Wahl bleibt und „nie" bedeutet.

Die BLE-Kopplung selbst legt NimBLE im NVS ab, unabhängig davon. Ein
Firmware-Update löscht beides nicht — nur ein `esptool erase_flash` räumt auf.

---

## Projektaufbau

```
src/main.cpp            Ausgänge, Leistungslogik, Webserver, WLAN, LED, Tiefschlaf
src/tlp_ble.cpp         BLE: Scan, Verbindung, Bonding, Reconnect, Belegung
include/tlp_ble.h       Schnittstelle dazu
include/tlp_remote.h    Tastenerkennung TrailLightPro -- reine Logik, ohne BLE
include/beauty_remote.h Tastenerkennung Beauty-R1 -- dito
web/                    Quellen der Weboberfläche (CSS, JavaScript)
data/                   was ins SPIFFS wandert -- nur noch logo-192.png
test/test_decoder/      Host-Test der Tastenerkennung TrailLightPro
test/test_beauty/       Host-Test der Tastenerkennung Beauty-R1
tools/gzip_assets.py    packt web/ vor jedem Build in include/web_assets.h
tools/release_notes.py  erzeugt den Release-Text aus FW_VERSION und der Historie
tools/make_installer.py sortiert eine Version ins Installer-Repo ein
docs/                   Hardware-Dokumentation und Screenshots
```

Die Aufteilung folgt einer Regel: **der NimBLE-Host-Task macht nichts
Langsames.** Der Notify-Callback legt die erkannte Taste nur in eine
Ringpuffer-Queue; verbinden, abonnieren und die Queue leeren geschieht im
Arduino-`loop()`. Die Webhandler laufen im AsyncTCP-Task und setzen
ausschließlich Wünsche — sie blockieren nie.

---

## Bauen und Flashen

```bash
pio run                       # bauen
pio run -t upload             # Firmware
pio run -t uploadfs           # Dateisystem
pio device monitor            # Log, 115200 Baud
```

### Warum die Versionen festgenagelt sind

```ini
platform = espressif32@6.9.0        ; Arduino-ESP32 2.0.17 / IDF 4.4
board_build.partitions = min_spiffs.csv
lib_deps =
    esp32async/AsyncTCP@^3.4.1
    esphome/ESPAsyncWebServer-esphome@^3.3.0
    h2zero/NimBLE-Arduino@^1.4.2
```

- **`espressif32@6.9.0`** passt zu NimBLE-Arduino 1.4.x. Ab espressif32 7
  (Arduino 3.x) braucht es NimBLE 2.x, und dort hat sich die API geändert
  (`NimBLEScanCallbacks`, `onDisconnect(reason)`, …). Der Code hier passt
  nicht auf 2.x.
- **`min_spiffs.csv`** hat **zwei** App-Slots zu je 1,875 MB. Das ist die
  Voraussetzung für die Aktualisierung über die Weboberfläche: OTA schreibt
  das neue Abbild immer in den jeweils anderen Slot und schaltet danach um.
  Mit dem früher verwendeten `huge_app.csv` (ein Slot, 3 MB) gibt
  `esp_ota_get_next_update_partition()` `NULL` zurück und `Update.begin()`
  scheitert — mit einem Slot müsste sich die laufende Firmware selbst
  überschreiben.

  Die Firmware belegt davon rund 62 %, es bleiben etwa 750 KB Luft. Möglich
  wurde der Wechsel erst dadurch, dass CSS und JavaScript in der Firmware
  liegen: im SPIFFS stehen nur noch 128 KB zur Verfügung, und darin ist
  außer `logo-192.png` nichts mehr unterzubringen.

  Der Wechsel der Tabelle geht **nicht** über OTA. Er braucht einmalig
  `upload` und `uploadfs` über Kabel — SPIFFS wandert dabei von `0x310000`
  nach `0x3D0000` und ist vorher unformatiert. Der NVS-Bereich liegt in
  beiden Tabellen bei `0x9000`: WLAN-Zugang, BLE-Kopplung und
  Tastenbelegung überleben den Wechsel. (Am Gerät nachgemessen.)

### Kommt das Board nicht in den Bootloader

Manche Platinen (etwa mit externem FTDI ohne Reset-Beschaltung) lassen sich
nicht automatisch umschalten. Dann bei `Connecting......` die **BOOT-Taste
halten**, kurz **EN/RST** antippen, BOOT loslassen.

---

## Release veröffentlichen

**Die Versionsnummer entscheidet.** Steht sie auf einem runden Zehner, wird
beim nächsten Push auf `main` veröffentlicht — sonst nicht:

| `FW_VERSION` | beim Push |
|---|---|
| `2026.09.0316` | nur CI |
| `2026.09.0319` | nur CI |
| `2026.09.0320` | **Release** |
| `2026.09.0321` | nur CI |
| `2026.09.0330` | **Release** |

Damit bleibt die Entscheidung bei dir, ohne dass du dafür etwas anderes tun
musst als beim Hochzählen kurz nachzudenken: Arbeitsstände laufen als
`0321`, `0322`, `0323` durch, und wenn ein Stand raus soll, springst du auf
`0330`.

Soll doch einmal eine Zwischenversion veröffentlicht werden, geht das über
**Actions → „Release veröffentlichen" → Run workflow** — von Hand angestoßen
gilt die Zehnerregel nicht.

Der Lauf ([`release.yml`](.github/workflows/release.yml)) macht den Rest:

| Schritt | |
|---|---|
| Version lesen | aus `FW_VERSION` — sie ist die Quelle, der Tag folgt ihr |
| Freigabe | runder Zehner, oder von Hand angestoßen |
| Tag prüfen | gibt es ihn schon, passiert nichts weiter |
| Decoder-Test | scheitert er, entsteht kein Release |
| Bauen | Firmware und Dateisystem |
| Text erzeugen | [`tools/release_notes.py`](tools/release_notes.py) |
| Tag setzen | annotiert, auf dem gebauten Stand |
| Release anlegen | mit Text und den vier Binaries |
| Installer nachziehen | neue Version auf <https://tlp.i-rensen.de/> |

Zwei Eingaben gibt es, beide freiwillig: eine **Überschrift** für die erste
Zeile, und **Entwurf** — dann entsteht das Release ungelistet zum Gegenlesen,
und der Installer bleibt außen vor, bis du es veröffentlichst.

### Warum der Tag der Version folgt und nicht umgekehrt

`2026.09.0300` war einmal doppelt vergeben: einmal vor und einmal nach dem
Asset-Umbau, zwei verschiedene Binaries unter einer Nummer. Die
Update-Funktion im Gerät vergleicht Versionsstrings — sie kann die zwei
nicht auseinanderhalten. Deshalb liest der Workflow `FW_VERSION` und legt
sich quer, wenn der Tag bereits existiert.

### Was im Release-Text steht

Erzeugt aus der Historie seit dem letzten Tag: jeder Commit mit Betreff und
vollständigem Rumpf, dazu die Dateigrößen und der Vergleichslink.

Davor steht eine Anleitung zum Einspielen, und die richtet sich nach dem,
was sich tatsächlich geändert hat:

- **Hat die Partitionstabelle gewechselt**, sagt der Text, dass diese
  Version einmalig ein Kabel braucht — ein Tabellenwechsel lässt sich nicht
  über OTA einspielen.
- **Hat sich etwas in `data/` geändert**, weist er zusätzlich auf
  `uploadfs` hin.
- **Sonst** beschreibt er den normalen Weg über ⚙️ → *Update*.

Den Text vorher ansehen, ohne etwas zu veröffentlichen:

```bash
python tools/release_notes.py
```

---

## Test ohne Hardware

Die Tastenerkennung ist bewusst von BLE getrennt und lässt sich auf dem PC
prüfen:

```bash
pio test -e native
```

Es gibt zwei Testsuiten, eine je Bauart. Beide laufen mit demselben Aufruf.

[`test/test_decoder/`](test/test_decoder/) — **TrailLightPro**. Spielt die
gemessenen Byte-Folgen aller sieben Tasten durch und prüft zusätzlich die
beiden Fälle, in denen die Erkennung früher danebenlag:

- **Rauschen innerhalb eines offenen Blocks.** Gehen die Bewegungsframes
  verloren, darf nichts geschaltet werden. Vorher fiel das auf „Mitte" durch —
  aus einem Richtungsdruck wurde das Bremslicht.
- **Verlorener Release.** Bleibt der abschließende Report aus, muss der Block
  nach `TLP_BLOCK_TIMEOUT_MS` verfallen. Vorher war danach jeder Tastendruck
  um einen versetzt.

[`test/test_beauty/`](test/test_beauty/) — **Beauty-R1**. Dieselben sieben
Tasten als Wischgesten, dazu die drei Stellen, an denen diese Remote eigen
ist:

- **Der Hover-Frame gehört zu zwei Tasten.** Er wird nur dann zur oberen der
  beiden unteren Tasten, wenn danach im Fenster wirklich nichts mehr kommt —
  geprüft in beiden Richtungen, 190 ms davor und 40 ms danach.
- **Der Endpunkt einer Geste steckt im letzten Frame ohne Tip Switch**, das
  lose Release-Frame danach trägt dagegen veraltete Koordinaten. Wer beide
  verwechselt, bekommt aus jeder Geste die falsche Richtung.
- **Die untere Taste kippt zwischen Vol+ und Vol−**, beide müssen dieselbe
  Taste liefern.

Die Zeit kommt als Parameter in `feed()` herein, damit der Test die Uhr
stellen kann und die Datei frei von Hardware bleibt.

Er braucht ein `g++` auf dem Rechner; die Firmware baut auch ohne.

---

## Fehlersuche

**Die Seite kommt ohne Gestaltung, nichts ist klickbar.**
Das Dateisystem fehlt. `pio run -t uploadfs` nachholen. Tritt typischerweise
nach einem Wechsel der Partitionstabelle auf.

**Das Gerät meldet AP-Modus, es ist aber kein Netz zu sehen.**
Mit aktueller Firmware behoben. Ältere Stände ließen die Station mit
Auto-Reconnect weiterlaufen, was den AP vom Kanal riss.

**Die Fernbedienung verbindet sich nicht.**
Der Log nennt den Grund. `rc=13` ist `BLE_HS_ETIMEOUT` — die Remote schläft
und wirbt nicht; eine Taste drücken. Der Wiederholabstand wächst dabei von
5 auf 20 Sekunden, damit ein schlafendes Gerät nicht dauernd den `loop()`
blockiert. Hilft das nicht: *Kopplung löschen*, Remote in den Pairing-Modus,
neu suchen. **Sie darf nicht mit einem Handy verbunden sein.**

**Kein HID-Service gefunden.**
Dann nutzt das Gerät BT Classic HID statt BLE. Damit kann diese Firmware
nicht umgehen.

**„Bauart der Fernbedienung nicht erkannt — keine Tasten".**
Die Report Map passt zu keiner der beiden bekannten Remotes. Das Gerät
verbindet sich dann zwar, abonniert aber nichts — absichtlich, sonst
schaltete es auf gut Glück die falschen Lampen. Eine unbekannte Remote muss
erst durch den Sniffer (Projekt *BLE-HID-Sniffer*), dann kommt ihre
Signatur zu `SIG_TLP` und `SIG_BEAUTY` in
[`src/tlp_ble.cpp`](src/tlp_ble.cpp) dazu.

**Eine Taste schaltet die falsche Lampe — oder gar nichts.**
Erst messen, dann ändern. Es gibt dafür einen Schalter, der jeden
eingehenden HID-Report roh auf Serial legt:

```bash
PLATFORMIO_BUILD_FLAGS="-D TLP_BLE_LOG_REPORTS=1" pio run -t upload -t monitor
```

Jede Zeile `[ROH] <ms> id<n> len=<n> <bytes>` ist ein Report, direkt aus dem
Notify-Callback. Ausgeschaltet fällt der Block beim Übersetzen weg. An der
Beauty-R1 ist das gefahrlos — sie schweigt im Leerlauf; an der
TrailLightPro läuft der Monitor voll, weil ID 5 im 35-ms-Takt durchfeuert.

**Die Beauty-R1 taucht beim Suchen nicht auf.**
Sie schläft und wirbt dann nicht mehr. Eine Taste drücken und sofort
noch einmal **Suchen**.

**Serieller Port lässt sich nicht öffnen („Zugriff verweigert").**
Ein anderes Programm hält ihn — meist ein offener Monitor in der IDE.

**Die Akkuanzeige steht auf 0 %.**
Auf einem nackten Entwicklungsboard hängt kein Spannungsteiler an GPIO 34,
der Wert ist dann bedeutungslos.

---

## Bekannte Grenzen

- **Kein PWA-Vollbild.** Die Installation als App verlangt einen sicheren
  Kontext; `http://traillightpro.local` ist keiner. Deshalb der Vollbild-Knopf
  über die Fullscreen-API. Wer es dauerhaft will: in Chrome unter
  `chrome://flags` → *Insecure origins treated as secure* die Herkünfte
  `http://traillightpro.local` und `http://192.168.4.1` eintragen — beide,
  denn AP- und WLAN-Betrieb sind verschiedene Herkünfte. Auf iOS genügt
  „Zum Home-Bildschirm".
- **Der Service Worker registriert sich aus demselben Grund nicht.**
- **Das WLAN-Passwort steht im ausgelieferten HTML** und ist über „Quelltext
  anzeigen" lesbar.
- **Keine Zugangskontrolle, nirgends.** Wer das Gerät im Netz erreicht, kann
  die Relais schalten, die WLAN-Daten ändern, die Kopplung löschen und seit
  der OTA-Funktion auch Firmware aufspielen. Ein Login allein vor `/update`
  wäre Fassade gewesen; entweder alles oder nichts. Für ein Prüfgerät, das
  meist seinen eigenen Access Point aufspannt, ist das vertretbar — in einem
  fremden WLAN ist es das nicht.
- **Kein Blinktakt.** Die Ausgänge sind reine Relais; ein echter Blinkgeber
  müsste in der Firmware entstehen.
- **Der Lastabwurf arbeitet pro Ausgang.** Fällt eines von zwei
  Schlusslichtern ab, bleibt das andere an. Für ein Prüfgerät hinnehmbar, am
  Fahrzeug wäre es ein Mangel.
- **Nach fehlgeschlagener WLAN-Anmeldung bleibt es im AP-Modus**, bis neu
  gestartet oder neue Zugangsdaten gespeichert werden. Ein zyklischer
  Wiederholversuch würde den AP stören — und der ist in dem Moment die
  einzige Zugangsmöglichkeit.
- **Die obere der beiden unteren Tasten der Beauty-R1 braucht 300 ms.** Sie
  sendet keinen eigenen Code, sondern wird daran erkannt, dass nach ihrem
  Hover-Frame nichts mehr kommt. Ob das Absicht der Remote ist oder ein
  schwacher Taster, ist offen — gegengeprüft am Handy wurde es nicht.
- **Bricht die Fernbedienung weg, bleiben ihre Lampen an.** Bewusst so: das
  Gerät hat man beim Prüfen in der Hand. Einziges Auffangnetz ist damit die
  [Ruheabschaltung](#akkuschutz-ruheabschaltung) — die sich über „0 = nie"
  abschalten lässt. Steht sie auf 0, gibt es keinen automatischen Schutz
  gegen eine Lampe, die eine inzwischen leere Remote eingeschaltet hat.
- **Keine Strommessung.** Die Leistungsgrenze rechnet ausschließlich mit der
  festen Watt-Tabelle aus `outputPins[]`. Ein Anhänger mit Masseschluss —
  also genau der Grund, warum man ihn prüft — wird durchgeschaltet, ohne
  dass die Firmware etwas bemerkt. Dafür bräuchte es Shunts in der Hardware.
- **Die Startseite braucht rund 10,7 KB am Stück.** Sie entsteht durch
  Verkettung und wird für die Antwort noch einmal kopiert — rund 21 KB je
  gleichzeitigem Abruf. Für den Betrieb reicht das: gemessen laufen zwei
  parallele Seitenabrufe (20 von 20) und zwei Browser mit je Seite, CSS,
  JavaScript und Logo (24 von 24) ohne einen einzigen Fehlschlag, und mehr
  als ein bis zwei gleichzeitige Zugriffe gibt es an einem Prüfgerät nicht.
  Erst bei rund zehn parallelen Abrufen der Startseite kommen **503** — die
  ehrliche Variante, denn früher kam HTTP 200 mit stillschweigend
  abgeschnittener Seite.

  Zu beachten bleibt nur `PAGE_RESERVE` in
  [`src/main.cpp`](src/main.cpp): Der Wert muss über der Seitengröße
  bleiben, sonst vergrößert `String` mitten im Aufbau nach. Als die Reiter
  dazukamen, wuchs die Seite um 1,4 KB und lief über die damaligen 10240
  hinaus. Ein Template in `PROGMEM` oder `beginChunkedResponse()` drückte
  die Spitze auf etwa 1 KB — lohnt sich bei dieser Nutzung aber nicht.

---

## Lizenz

[MIT](LICENSE) — © 2026 MeisterTR

Nutzung, Änderung und Weitergabe sind frei, solange der Lizenzhinweis
erhalten bleibt. Die Software wird **ohne jede Gewährleistung** bereitgestellt.

> Das ist ein Prüfgerät, keine zugelassene Fahrzeugkomponente. Wer die
> Schaltlogik an einem Fahrzeug im öffentlichen Verkehr einsetzt, ist selbst
> für die Einhaltung der geltenden Vorschriften verantwortlich.
