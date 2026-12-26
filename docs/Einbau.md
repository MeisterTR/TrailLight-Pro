# Hardware und Einbau

[← zurück zur Startseite](../README.md)

Alle Teile stehen in der [Bauteilliste](../README.md#bauteilliste). Dazu brauchst du Lötkolben, Seitenschneider, Schrumpfschlauch und ein Multimeter mit Durchgangsprüfung.

> [!WARNING]
> Löte nur, wenn der **Akku abgeklemmt** ist. Ein Lithium-Akku liefert bei einem Kurzschluss sehr viel Strom. Die Sicherung kommt direkt an den Pluspol, bevor du irgendetwas anderes anschließt.

## So funktioniert es

Der Akku versorgt die Platine und über eine gemeinsame Schiene alle Relais. Zieht ein Relais an, liegen die 12 V am passenden Stift der Steckdose. Geschaltet wird also **Plus**, wie am Auto. Die Masse läuft für alle Leuchten gemeinsam über Stift 3 zurück.

```
Akku +  ── Sicherung 7,5 A ── Schalter ──┬── 12-V-Eingang der Platine
                                         └── COM aller Relais ── NO ── Stifte 7, 5, 1, 4, 2, 8, 6
Akku −  ───────────────────────────────────── GND der Platine ─────── Stift 3
```

## Platine vorbereiten

### 1. Die 12-V-Schiene

<img src="hardware/01-com-sammelschiene.jpg" width="380" alt="Unterseite der Platine: Eine dicke Lötschiene verbindet die COM-Anschlüsse aller Relais">

Verbinde auf der **Unterseite** die COM-Anschlüsse aller Relais zu einer durchgehenden Schiene, am besten mit einem dicken Draht. Von der Schiene führt ein Draht zum Plus der Versorgungsklemme.

- Hier fließt der Strom aller Lampen zusammen, also nicht mit Lötzinn und Drahtstärke sparen.
- Keine Brücken zu den Leiterbahnen daneben.

**Prüfen:** Mit dem Durchgangsprüfer von der Schiene zu jedem COM-Anschluss. Alle müssen piepsen.

### 2. Der Spannungsteiler für die Akkuanzeige

Zwei Widerstände bringen die Akkuspannung auf ein Maß, das der ESP32 messen kann. Bei 12 V liegen am Messeingang etwa 2,1 V.

```
12-V-Schiene ──[ 47 kΩ ]──┬──[ 10 kΩ ]── GND
                          └── G34
```

| Widerstand | Farbringe | von | nach |
|---|---|---|---|
| 47 kΩ | gelb, violett, orange, gold | 12-V-Schiene | `G34` |
| 10 kΩ | braun, schwarz, orange, gold | `G34` | `GND` |

<p>
  <img src="hardware/02-spannungsteiler.png" width="250" alt="Unterseite: Der 47-Kiloohm-Widerstand ist an G34 angelötet">
  &nbsp;
  <img src="hardware/03-gpio34-abgriff.png" width="222" alt="Oberseite: Der 10-Kiloohm-Widerstand sitzt auf der Stiftleiste neben dem ESP32">
</p>

Halte die Drähte kurz und isoliere sie mit Schrumpfschlauch. Ein Kondensator mit 100 nF parallel zum 10-kΩ-Widerstand beruhigt die Anzeige, nötig ist er nicht.

<img src="hardware/04-verdrahtung-unterseite.png" width="250" alt="Unterseite fertig verdrahtet: isolierte 12-V-Schiene, Widerstand zu G34 und Draht zur Versorgungsklemme">

**Prüfen, ohne Akku:** Zwischen Schiene und GND etwa 57 kΩ, zwischen `G34` und GND etwa 10 kΩ.

### 3. Die Status-LED

<img src="hardware/05-status-led.png" width="300" alt="Grüne LED mit zwei isolierten Drähten an der Stiftleiste der Platine">

- Langes Bein (Plus) über den Widerstand mit **220 Ω** an **`G2`**
- Kurzes Bein (Minus) an **`GND`**

<img src="hardware/06-pinbeschriftung.png" width="300" alt="Beschriftung der Stiftleiste auf der Unterseite: G0 und G4, darunter G15 und G2">

> [!CAUTION]
> Auf den Fotos sitzt die LED noch an `G0`. **Nimm `G2`**, eine Reihe darunter. An `G0` zieht die LED den Pin beim Einschalten nach unten, und der ESP32 startet im Programmiermodus statt mit der Firmware.

## Verdrahtung

### Stromversorgung

1. **Sicherung** direkt an den Pluspol des Akkus.
2. **Schalter** hinter die Sicherung. Er trennt das ganze Gerät und weckt es auch wieder aus dem Tiefschlaf.
3. Vom Schalter zum **12-V-Eingang der Platine** (Klemme für 7 bis 30 V).
4. Minuspol des Akkus an **GND** der Platine.

Durch Schalter und Kabel fließt der Strom aller Lampen, bei 60 W sind das gut 5 A. Das Loch im Gehäuse hat 15 mm. Viele runde Schalter in dieser Größe sind nur für 3 A gebaut, schau vorher ins Datenblatt. Für Plus und Minus vom Akku empfehle ich mindestens 1,5 mm².

Geladen wird mit dem 12,6-V-Ladegerät. Der Ladestecker des Akkus kommt durch das 11-mm-Loch im Mittelteil nach außen.

### Steckdose

Der Schließer (**NO**) jedes Relais kommt an den passenden Stift:

| Relais | GPIO | Leuchte | Stift | Leistung | Ader bei mir |
|---|---|---|---|---|---|
| 1 | 32 | Schlusslicht links | **7** | 10 W | violett, 18 cm |
| 2 | 33 | Schlusslicht rechts | **5** | 10 W | weiß, 16,5 cm |
| 3 | 25 | Blinker links | **1** | 21 W | orange, 15,5 cm |
| 4 | 26 | Blinker rechts | **4** | 21 W | grau, 14 cm |
| 5 | 27 | Nebelschlussleuchte | **2** | 21 W | violett, 11,5 cm |
| 6 | 14 | Rückfahrscheinwerfer | **8** | 16 W | weiß, 10,5 cm |
| 7 | 12 | Bremslicht | **6** | 42 W | orange, 10 cm |
| 8 | 13 | frei | – | – | – |
| – | GND | Masse | **3** | – | braun, 20 cm |

<img src="hardware/07-steckerbelegung.png" width="260" alt="13-polige Steckdose von hinten mit den Nummern der Stifte">

*Steckdose von hinten, so wie du sie beim Anschließen siehst.*

- Die Nummern der Relais stammen aus der [Gerätebeschreibung bei ESPHome](https://devices.esphome.io/devices/esp32e-relay-x8/), die Stifte aus der Norm für 13-polige Steckdosen (ISO 11446). **Klingel vor dem ersten Einsatz trotzdem jede Ader durch.**
- Die Aderfarben kannst du frei wählen. Die gestaffelten Längen sorgen dafür, dass sich nichts verspannt.
- Die Stifte 9 bis 13 (Dauerplus, Ladeleitung und ihre Massen) bleiben frei.

### Zusammenbau

Das Gehäuse besteht aus Boden, Mittelteil und Deckel. Die Druckdateien liegen auf [MakerWorld](https://makerworld.com/de/models/3918781-traillight-pro-gehause).

1. Sechs Einschmelzmuttern M4 mit dem Lötkolben in den Boden drücken.
2. Steckdose mit drei Schrauben M5 × 30 mm und Muttern aufs Mittelteil schrauben, dann Schalter und LED einsetzen.
3. Der Akku kommt ins Mittelteil, das Fach misst etwa 56 × 71 × 22 mm. Den Sicherungshalter daneben einkleben.
4. Die Platine liegt lose im Boden. Isoliere vorher ihre Lötseite, denn die 12-V-Schiene liegt dort offen.
5. Den Kabelbaum gegen Zug sichern.
6. Mittelteil und Deckel aufschrauben, mit Senkkopfschrauben: vier M4 × 35 mm durch den Deckel, zwei M4 × 12 mm neben der Steckdose.
7. Die vier Füße aus TPU an die unteren Ecken kleben.

**Fernbedienung am Deckel:** Es gibt einen Deckel mit eingelassenem Magneten (10 × 2 mm). Der Gegenmagnet wird in die Fernbedienung geklebt. Prüf vor dem Kleben, welche Seite angezogen wird.

## Erster Test

Halte die Reihenfolge ein, dann fallen Fehler früh auf.

1. **Ohne Akku:** 12-V-Schiene durchklingeln und den Spannungsteiler nachmessen (57 kΩ und 10 kΩ).
2. **Akku an, noch ohne Anhänger:** An `G34` sollten etwa 2,1 V gegen GND liegen.
3. **Startet es?** Die Status-LED blinkt, und am Handy taucht das WLAN `TrailLightPro` auf. Falls nicht, zuerst [flashen](Einrichtung.md#flashen).
4. **Ausgänge messen:** In der Weboberfläche jede Leuchte einzeln einschalten und an der Steckdose zwischen dem Stift und Stift 3 nachmessen. Eingeschaltet liegt die Akkuspannung an, ausgeschaltet nichts.
5. **Anhänger anstecken** und den Testlauf starten.

## Akkuanzeige

Die Firmware warnt nur, sie schaltet einen leeren Akku **nicht** ab. Für ein Pack mit 3 Zellen ist die Anzeige außerdem zu optimistisch:

| Spannung laut Anzeige | je Zelle | angezeigter Ladestand |
|---|---|---|
| 12,6 V | 4,2 V, voll | 100 % |
| 11,1 V | 3,7 V | 74 % |
| 10,5 V | 3,5 V | 63 % |
| 9,0 V | 3,0 V, **leer** | 37 % |
| 8,0 V | 2,7 V, tiefentladen | 20 %, erst jetzt warnt die LED |

> [!IMPORTANT]
> Lade spätestens bei **50 %** nach und nimm nur ein Akkupack mit Schutzschaltung. Sie trennt die Zellen, bevor sie Schaden nehmen.

Wenn du die Firmware selbst baust, kannst du die Anzeige anpassen. Die Werte stehen oben in [`src/main.cpp`](../src/main.cpp):

| Wert | jetzt | für 3 Zellen (9,0 bis 12,6 V) |
|---|---|---|
| `VOLTAGE_MIN` | 1,15 | **1,50** |
| `VOLTAGE_MAX` | 2,10 | 2,10 |

Damit entsprechen 0 % genau 9,0 V, und die Warnungen kommen bei 9,7 V (20 %) und 9,4 V (10 %).

Rechnerisch hat der Spannungsteiler den Faktor 5,7, die Firmware rechnet mit 6. Zusammen mit der Messgenauigkeit des ESP32 kann die Anzeige ein paar Zehntel Volt danebenliegen. Genauer wird es so: Miss den Akku mit dem Multimeter und setze `BATTERY_DIVIDER` auf 6 × gemessene Spannung ÷ angezeigte Spannung. Danach ist `VOLTAGE_MIN` = 9,0 ÷ Faktor und `VOLTAGE_MAX` = 12,6 ÷ Faktor.

## Fehlersuche

| Beobachtung | Mögliche Ursache |
|---|---|
| Nichts tut sich | Sicherung, Schalter, oder die Schutzschaltung des Akkus hat abgeschaltet (kurz ans Ladegerät) |
| Gerät startet nicht, ohne die LED aber schon | LED hängt an `G0` statt an `G2` |
| LED blinkt langsam, je 1 Sekunde an und aus | Dateisystem fehlt, [noch einmal flashen](Einrichtung.md#flashen) |
| LED blinkt schnell, Anzeige 0 % | Spannungsteiler fehlt, ist unterbrochen oder hat keinen Kontakt zur 12-V-Schiene |
| Relais klickt, Leuchte bleibt dunkel | Schiene unterbrochen, Ader am Öffner (NC) statt am Schließer (NO), oder die Lampe ist defekt |
| Leuchten glimmen mit oder es leuchtet die falsche | Masse an Stift 3 hat keinen Kontakt, am Gerät oder im Anhänger |
| Eine Leuchte geht aus, sobald eine andere angeht | kein Fehler, das ist die [Leistungsgrenze](Funktionen.md#leistungsgrenze) |

## Andere Platinen

Du kannst auch ein anderes ESP32-Board mit eigenen Relais oder MOSFETs nehmen. Achte auf drei Dinge:

- Die Ausgänge sind **aktiv HIGH**: 3,3 V am Pin schalten ein.
- **GPIO 12** muss beim Einschalten sicher auf LOW liegen, sonst wählt der ESP32 die falsche Spannung für seinen Flash-Speicher und startet nicht zuverlässig. Im Zweifel hilft ein Pulldown-Widerstand.
- Geschaltet werden muss **Plus**. Alle Leuchten im Anhänger hängen an einer gemeinsamen Masse, ein Schalter im Minus würde nicht funktionieren.

Pins und Wattzahlen stehen in der Tabelle `outputPins[]` in [`src/main.cpp`](../src/main.cpp).

<sub>Diese Seite ersetzt die alte Werkstattnotiz [Platinenmodifikation.pdf](hardware/Platinenmodifikation.pdf). Zwei Angaben darin sind überholt: die LED an GPIO 0 und der geschaltete Minuspol.</sub>
