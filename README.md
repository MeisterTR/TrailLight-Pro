<p align="center">
  <img src="docs/banner.png" width="100%" alt="MeisterTR: Keine Probleme, sondern Lösungen.">
</p>

<p align="center">
  <img src="docs/logo.png" width="220" alt="Logo: Anhänger mit Lichtsymbol und Funkwellen, darunter der Schriftzug TrailLight|pro">
</p>

<h1 align="center">TrailLight Pro</h1>

<p align="center">
  <b>Anhängerbeleuchtung prüfen, allein und ohne Zugfahrzeug.</b><br>
  Jede Leuchte einzeln schalten, mit dem Handy oder einer kleinen Bluetooth-Fernbedienung. Der Strom kommt aus dem eingebauten Akku.
</p>

<p align="center">
  <img src="https://img.shields.io/badge/Hardware-ESP32_Relay_X8-555555" alt="Hardware: ESP32 Relay X8">
  <img src="https://img.shields.io/badge/Anh%C3%A4nger-13--polig%2C_12_V-41BDF5" alt="Anhänger: 13-polig, 12 V">
  <a href="https://meistertr.github.io/TrailLight-Pro-installer/"><img src="https://img.shields.io/badge/Flashen-im_Browser-2EA44F" alt="Flashen: im Browser"></a>
  <img src="https://img.shields.io/badge/getestet_an-einem_Eigenbau-FF7A2F" alt="Getestet an einem Eigenbau">
  <a href="LICENSE"><img src="https://img.shields.io/badge/Lizenz-MIT-blue" alt="Lizenz: MIT"></a>
</p>

<p align="center">
  <img src="docs/geraet.jpg" width="820" alt="TrailLight Pro: schwarzes Handgerät mit 13-poliger Steckdose, auf dem Deckel sitzt die Bluetooth-Fernbedienung">
</p>

<p align="center">
  <img src="docs/ui-ruhe.png" width="260" alt="Weboberfläche: sieben Leuchten, alle aus, darüber der Knopf Testlauf starten">
  &nbsp;
  <img src="docs/ui-aktiv.png" width="260" alt="Weboberfläche: beide Schlusslichter, Blinker links und Rückfahrscheinwerfer leuchten in ihrer Farbe">
</p>

## Inhalt

**Auf dieser Seite**

- [Was es kann](#was-es-kann)
- [Sicherheit](#sicherheit)
- [Flashen: anschließen, klicken, fertig](#flashen-anschließen-klicken-fertig)
- [Passt es zu meinem Anhänger?](#passt-es-zu-meinem-anhänger)
- [Bauteilliste](#bauteilliste)
- [In vier Schritten nachbauen](#in-vier-schritten-nachbauen)
- [So hängt alles zusammen](#so-hängt-alles-zusammen)
- [Lizenz](#lizenz)

**Ausführliche Anleitungen**

| Seite | Darum geht es |
|---|---|
| [Hardware und Einbau](docs/Einbau.md) | Platine vorbereiten, Verdrahtung, erster Test, Fehlersuche |
| [Flashen und Einrichten](docs/Einrichtung.md) | Firmware aufspielen, WLAN, Fernbedienung koppeln, Updates |
| [Funktionen im Detail](docs/Funktionen.md) | was jede Funktion genau macht und wo ihre Grenzen sind |
| [Schnittstellen](docs/Schnittstellen.md) | alles per HTTP schalten und abfragen |
| [Technik und Entwicklung](docs/Entwicklung.md) | Aufbau der Software, selbst bauen, Tests, Releases |
| [Änderungen](CHANGELOG.md) | was sich in welcher Version geändert hat |

## Was es kann

| | |
|---|---|
| **Sieben Leuchten** | Schlusslicht links und rechts, Blinker links und rechts, Bremslicht, Nebelschlussleuchte und Rückfahrscheinwerfer, jede einzeln |
| **Bedienung mit dem Handy** | Weboberfläche im Browser, keine App nötig |
| **Testlauf** | schaltet alle Leuchten nacheinander durch, 1 bis 10 Sekunden pro Leuchte |
| **Eigenes WLAN** | spannt sein eigenes Netz auf oder meldet sich in deinem an |
| **Bluetooth-Fernbedienung** | optional, sieben Tasten, frei belegbar |
| **Leistungsgrenze** | höchstens 60 W gleichzeitig. Wird es mehr, geht das am längsten brennende Licht aus |
| **Ruheabschaltung** | schläft nach 10 Minuten ohne Bedienung ein, die Zeit ist einstellbar |
| **Updates mit dem Handy** | neue Firmware im Browser hochladen, ohne Kabel |

Alles läuft auf dem Gerät selbst, ohne Cloud und ohne Internet. Alle Einzelheiten stehen unter [Funktionen im Detail](docs/Funktionen.md).

## Sicherheit

> [!WARNING]
> **Nachbau auf eigene Gefahr, ohne Gewähr.**
> - **Ein Lithium-Akku kann brennen.** Nimm nur ein Akkupack mit eingebauter Schutzschaltung (BMS) und lade es nur mit einem passenden 12,6-V-Ladegerät. Die Firmware warnt bei schwachem Akku nur, sie schaltet ihn nicht ab.
> - **Die Sicherung ist Pflicht** und gehört direkt an den Pluspol des Akkus. Die Firmware misst keinen Strom. Hat der Anhänger einen Kurzschluss, trennt nur die Sicherung.
> - Das ist ein **Prüfgerät**, keine zugelassene Fahrzeugkomponente. Es ist nicht für die Fahrt und nicht für den Dauerbetrieb gedacht.
> - Es gibt **keinen Passwortschutz**. Wer im selben WLAN ist, kann schalten, die Einstellungen ändern und Firmware aufspielen. Das Passwort des eigenen Netzes ist fest eingebaut und steht in dieser Anleitung. Häng das Gerät nicht in fremde Netze und nie ins Internet.

## Flashen: anschließen, klicken, fertig

Du brauchst keine Programmierumgebung. Die fertige Firmware kommt direkt aus dem Browser auf die Platine:

1. **Platine anschließen.** Sie hat keine USB-Buchse, deshalb kommt ein USB-Seriell-Adapter an die Stiftleiste neben dem ESP32. Strom bekommt sie über ihre eigene Klemme.

   | Adapter (3,3 V) | Platine |
   |---|---|
   | TX | RX |
   | RX | TX |
   | GND | GND |

2. **Installer öffnen:** [meistertr.github.io/TrailLight-Pro-installer](https://meistertr.github.io/TrailLight-Pro-installer/), am Rechner mit Chrome oder Edge.
3. **Flashen:** Taste `IO0` halten, `EN` kurz drücken, `IO0` loslassen. Dann auf **Firmware installieren** klicken und den Anschluss auswählen. Nach etwa zwei Minuten ist alles drauf.

Das war das einzige Mal mit Kabel. Updates lädst du später [mit dem Handy](docs/Einrichtung.md#updates) hoch. Mehr dazu: [Flashen und Einrichten](docs/Einrichtung.md#flashen).

## Passt es zu meinem Anhänger?

| Anhänger | Stand |
|---|---|
| **13-poliger Stecker, 12 V** | dafür ist das Gerät gebaut |
| 7-poliger Stecker, 12 V | mit einem handelsüblichen Adapter, ungetestet. Einen Rückfahrscheinwerfer kennt der 7-polige Stecker nicht |
| LED-Leuchten | ungetestet. Das Gerät schaltet nur 12 V ein und aus, das sollte passen |
| 24 V (Lkw) | nein |

Erprobt an meinem eigenen Gerät: Weboberfläche, Flashen im Browser, Updates über WLAN und beide Fernbedienungen. Rückmeldungen zu anderen Anhängern sind willkommen, gern als [Issue](../../issues).

## Bauteilliste

| Teil | Worauf es ankommt |
|---|---|
| **ESP32-Relaisboard, 8 Kanäle** | im Handel als „ESP32 Relay X8“, Eingang 7 bis 30 V. Sieben Relais werden gebraucht, eins bleibt frei |
| **Anhänger-Steckdose** | 13-polig, 12 V |
| **Akku** | 3 Zellen Li-Ion in Reihe (3S), voll geladen 12,6 V, **mit Schutzschaltung (BMS)** |
| **Ladegerät** | für 3 Zellen Li-Ion, 12,6 V, zum Beispiel mit 1 A |
| **Schalter** | rund, für ein Einbauloch mit 15 mm, für mindestens 7,5 A bei 12 V |
| **Sicherung** | Kfz-Flachsicherung MINI 7,5 A mit Halter |
| **LED** | grün, 5 mm, dazu ein Widerstand mit 220 Ω |
| **Zwei Widerstände** | 47 kΩ und 10 kΩ, für die Akkuanzeige |
| **Kabel** | sieben Adern und Masse zur Steckdose, dazu Plus und Minus vom Akku |
| **Gehäuse** | aus dem 3D-Drucker: Boden, Mittelteil und Deckel, dazu vier Füße aus TPU und der Sicherungshalter. [Druckdateien auf MakerWorld](https://makerworld.com/de/models/3918781-traillight-pro-gehause) |
| **Schrauben** | 3 × M5 × 30 mm mit Muttern für die Steckdose, 4 × M4 × 35 mm und 2 × M4 × 12 mm mit Senkkopf für die Deckel |
| **Einschmelzmuttern** | 6 × M4, sie sitzen im Gehäuse und halten die Deckelschrauben |
| **USB-Seriell-Adapter** | 3,3 V, zum Beispiel mit CP2102, CH340 oder FTDI. Nur für das erste Flashen |
| **Bluetooth-Fernbedienung** (optional) | Selfie-Fernbedienung mit Steuerkreuz und sieben Tasten, meldet sich als `BLE-M3` oder `Beauty-R1` |
| **Zwei Magnete** (optional) | einer mit 10 × 2 mm für den Deckel, dazu ein Gegenstück für die Fernbedienung. So hält sie auf dem Gerät |

**Gehäuse:** Die Druckdateien gibt es auf [MakerWorld](https://makerworld.com/de/models/3918781-traillight-pro-gehause), mit Druckhinweisen und allen Platten. Du kannst das Gehäuse auch bei mir anfragen, am einfachsten über ein [Issue](../../issues).

## In vier Schritten nachbauen

**Du brauchst** die Teile aus der [Bauteilliste](#bauteilliste), einen Lötkolben und ein Multimeter. Etwas Löten gehört dazu.

1. **Platine vorbereiten:** 12-V-Schiene, zwei Widerstände und die LED anlöten → [Anleitung](docs/Einbau.md#platine-vorbereiten)
2. **Flashen** am Tisch, direkt im Browser mit dem [Installer](https://meistertr.github.io/TrailLight-Pro-installer/) → [Anleitung](docs/Einrichtung.md#flashen)
3. **Verdrahten:** Akku, Sicherung, Schalter und Steckdose anschließen → [Verdrahtung](docs/Einbau.md#verdrahtung)
4. **Testen**, erst mit dem Multimeter, dann mit dem Anhänger → [Erster Test](docs/Einbau.md#erster-test)

## So hängt alles zusammen

```mermaid
flowchart TD
    AKKU["Akku, 3 Zellen"] --> SI["Sicherung und Schalter"]
    SI --> TLP["TrailLight Pro: ESP32 mit Relais"]
    HANDY["Handy, Browser"] <-->|WLAN| TLP
    FB["Fernbedienung, optional"] -.->|Bluetooth| TLP
    TLP -->|7 x 12 V| DOSE["13-polige Steckdose"]
    DOSE --> ANH["Anhänger"]
```

## Lizenz

MIT, siehe [LICENSE](LICENSE). Das Projekt nutzt die Arbeit anderer:

- [Arduino für den ESP32](https://github.com/espressif/arduino-esp32) von Espressif (LGPL-2.1)
- [ESPAsyncWebServer](https://github.com/esphome/ESPAsyncWebServer) in der Fassung von ESPHome und [AsyncTCP](https://github.com/ESP32Async/AsyncTCP) (LGPL-3.0)
- [NimBLE-Arduino](https://github.com/h2zero/NimBLE-Arduino) von h2zero (Apache-2.0)
- [ESP Web Tools](https://github.com/esphome/esp-web-tools) für das Flashen im Browser (Apache-2.0)

<sub>Das Gerätebild ist am Computer gerendert, nach den Druckdateien und Fotos des gebauten Geräts. Die Weboberfläche ist mit Testdaten aufgenommen.</sub>
