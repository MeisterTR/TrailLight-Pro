# Flashen und Einrichten

[← zurück zur Startseite](../README.md)

## Flashen

Das Kabel brauchst du nur beim ersten Mal. Danach gehen [Updates](#updates) über WLAN.

### Im Browser

Das ist der einfachste Weg, installieren musst du dafür nichts. Du brauchst einen Rechner mit **Chrome oder Edge**. Firefox, Safari und Handys können nicht flashen.

1. **USB-Seriell-Adapter anschließen.** Die Platine hat keine USB-Buchse, aber neben dem ESP32 eine Stiftleiste mit `5V`, `TX`, `RX`, `GND` und `IO0`:

   | Adapter (3,3 V) | Platine |
   |---|---|
   | TX | RX |
   | RX | TX |
   | GND | GND |

   `5V` und `IO0` bleiben frei.

2. **Platine mit Strom versorgen**, über ihre eigene Klemme.
3. **In den Programmiermodus schalten:** Taste `IO0` gedrückt halten, `EN` kurz antippen, dann `IO0` loslassen.
4. **Installer öffnen:** [meistertr.github.io/TrailLight-Pro-installer](https://meistertr.github.io/TrailLight-Pro-installer/). Dort auf **Firmware installieren** klicken und den Anschluss des Adapters auswählen. Er heißt meist „CP2102“, „CH340“ oder „USB Serial Port“.
5. **Installieren.** Der Dialog fragt, ob das Gerät vorher gelöscht werden soll. Beim ersten Mal ja. Wenn du später noch einmal flashst und WLAN und Fernbedienung behalten willst, dann nein.
6. Nach etwa zwei Minuten ist alles drauf. Einmal `EN` drücken, das Gerät startet.

> [!CAUTION]
> Der Adapter muss auf **3,3 V** stehen. 5 V an `RX` können den ESP32 beschädigen.

Ein Entwicklungsboard mit eigener USB-Buchse steckst du einfach an. Adapter und Tasten brauchst du dann meist nicht.

### Mit PlatformIO

Wenn du etwas ändern willst, baust du die Firmware mit [PlatformIO](https://platformio.org/) selbst:

```powershell
git clone https://github.com/MeisterTR/TrailLight-Pro.git
```

```powershell
cd TrailLight-Pro
```

```powershell
pio run -t upload
```

```powershell
pio run -t uploadfs
```

- In [`platformio.ini`](../platformio.ini) steht der Anschluss `COM4`. Ist es bei dir ein anderer, hängst du ihn an: `--upload-port COM7`.
- `uploadfs` ist nur beim ersten Mal nötig, es bringt das Logo aufs Gerät. Ohne diesen Schritt läuft die Oberfläche, aber die Status-LED meldet einen Fehler.
- Auch hier gilt: Bei `Connecting......` die Taste `IO0` halten und `EN` kurz antippen.

Mehr dazu unter [Technik und Entwicklung](Entwicklung.md).

### Wenn das Flashen klemmt

| Beobachtung | Abhilfe |
|---|---|
| Der Knopf ist grau | falscher Browser, nimm Chrome oder Edge am Rechner |
| Kein Anschluss in der Liste | Treiber für den Adapter fehlt, oder es ist ein reines Ladekabel ohne Datenleitungen |
| Es bleibt beim Verbinden stehen | Platine ist nicht im Programmiermodus (Schritt 3), oder TX und RX sind vertauscht |
| „Zugriff verweigert“ | ein anderes Programm hält den Anschluss, meist ein offener Monitor in der Programmierumgebung |
| Bricht mittendrin ab | meist das Kabel oder ein Wackelkontakt an der Stiftleiste |

## Erster Start

Ohne gespeicherte WLAN-Daten macht das Gerät sein eigenes Netz auf:

| | |
|---|---|
| WLAN | `TrailLightPro` |
| Passwort | `12345678` |
| Adresse | `http://192.168.4.1` |

1. Gerät einschalten und das Handy mit dem WLAN `TrailLightPro` verbinden.
2. Im Browser `http://192.168.4.1` öffnen.
3. Fertig, du kannst sofort prüfen.

Meldet das Handy „kein Internet“, ist das normal. Bleib trotzdem verbunden, die Seite kommt vom Gerät selbst. Lädt sie nicht, schalte kurz die mobilen Daten aus.

So kannst du das Gerät dauerhaft nutzen. Ein eigenes WLAN ist nicht nötig, und unterwegs geht es ohnehin nur so.

## Ins eigene WLAN

1. ⚙️ → **Verbindung** → **WiFi-Netzwerke suchen**.
2. Netz auswählen, Passwort eingeben, **Einstellungen speichern**.
3. Das Gerät startet neu und ist danach unter `http://traillightpro.local` erreichbar.

Findet es das WLAN beim Einschalten nicht, macht es nach 10 Sekunden wieder sein eigenes Netz auf. Fällt das WLAN im Betrieb aus, passiert das nach 30 Sekunden. Du kommst also immer an die Einstellungen.

> [!NOTE]
> Das Gerät hat keinen Passwortschutz, und das gespeicherte WLAN-Passwort steht lesbar im Quelltext der Seite. Nutze es nur in einem Netz, in dem du allen vertraust.

## Fernbedienung koppeln

Die Fernbedienung ist optional. Unterstützt werden zwei Modelle, siehe [Fernbedienung](Funktionen.md#fernbedienung).

1. Fernbedienung einschalten. Sie darf **nicht mit einem Handy verbunden** sein.
2. ⚙️ → **Fernbedienung** → **Suchen** → **Geräte suchen**.
3. Gerät auswählen, der Haken bei **Fernbedienung aktiv** setzt sich von selbst.
4. **Fernbedienung speichern**. Das Gerät verbindet sich und tut das künftig nach jedem Einschalten von allein.

Die Beauty-R1 schläft schnell ein und taucht dann nicht in der Liste auf. Drück kurz vor dem Suchen eine Taste.

## Updates

<img src="ui-update.png" width="260" alt="Reiter Update: installierte Version, Erstellungsdatum, Größe und der Knopf Firmware-Datei wählen">

1. **Datei holen:** Auf der [Installer-Seite](https://meistertr.github.io/TrailLight-Pro-installer/) die Version wählen und **firmware.bin laden** antippen. Das geht mit jedem Browser, auch am Handy.
2. **Mit dem Gerät verbinden**, bei Bedarf wieder ins WLAN `TrailLightPro` wechseln.
3. ⚙️ → **Update** → **Firmware-Datei wählen** → **Aktualisierung starten**.
4. Nach etwa 15 Sekunden ist die Firmware übertragen. Alle Leuchten gehen aus, das Gerät startet neu, und die Seite lädt sich von selbst.

WLAN, Fernbedienung und Tastenbelegung bleiben erhalten.

**Kaputtmachen kannst du damit nichts.** Die neue Firmware kommt immer in einen zweiten Speicherbereich. Umgeschaltet wird erst, wenn sie vollständig da und geprüft ist. Bricht etwas ab, läuft die alte Version weiter.

Das Gerät lädt selbst nichts aus dem Internet. Ob es eine neue Version gibt, prüft dein Browser, und auch das nur, wenn das Gerät in deinem WLAN hängt.

| Meldung | Bedeutung |
|---|---|
| *Das ist kein ESP32-Image (Kennbyte 0xE9 fehlt)* | falsche Datei gewählt, zum Beispiel `spiffs.bin` |
| *Kein zweiter App-Slot* | sehr alte Firmware, einmal [per Kabel flashen](#flashen) |
| *Verbindung während der Übertragung abgebrochen* | WLAN weg, die alte Version läuft weiter. Einfach noch einmal versuchen |

## Fehlersuche

| Beobachtung | Abhilfe |
|---|---|
| `traillightpro.local` geht nicht | nicht jedes Handy kann solche Namen auflösen. Nimm die IP-Adresse aus dem Router |
| Fernbedienung verbindet sich nicht | Taste drücken, damit sie aufwacht. Hilft das nicht: **Kopplung löschen** und neu suchen. Sie darf nicht mit einem Handy verbunden sein |
| „Bauart nicht erkannt“ im Protokoll | dieses Modell kennt die Firmware nicht. Sie schaltet dann absichtlich nichts, siehe [Neue Fernbedienung einbauen](Entwicklung.md#neue-fernbedienung-einbauen) |
| Seite sieht nach einem Update alt aus | die Seite im Browser neu laden, dabei den Zwischenspeicher umgehen |
| Akkuanzeige steht auf 0 % | [Spannungsteiler](Einbau.md#2-der-spannungsteiler-für-die-akkuanzeige) prüfen |

Probleme mit der Verdrahtung stehen unter [Hardware und Einbau](Einbau.md#fehlersuche).
