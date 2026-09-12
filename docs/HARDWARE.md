# TrailLight Pro — Hardware-Aufbau

Aufbauanleitung für das Prüfgerät: Umbau der Relais-/MOSFET-Platine,
Spannungsmessung, Statusanzeige und Kabelbaum zur 13-poligen Steckdose.

Grundlage ist die Werkstattnotiz
[`hardware/Platinenmodifikation.pdf`](hardware/Platinenmodifikation.pdf); die
Fotos liegen einzeln daneben.

> **Vor dem Nachbau den Abschnitt
> [Abgleich mit der Firmware](#abgleich-mit-der-firmware) lesen.** Dort stehen
> zwei Punkte, an denen sich Notiz und Quellcode widersprechen — einer davon
> verhindert, dass der ESP32 überhaupt startet.

---

## Inhalt

- [Überblick](#überblick)
- [Stückliste](#stückliste)
- [Schritt 1 — COM-Sammelschiene](#schritt-1--com-sammelschiene)
- [Schritt 2 — Spannungsteiler für GPIO 34](#schritt-2--spannungsteiler-für-gpio-34)
- [Schritt 3 — Status-LED](#schritt-3--status-led)
- [Schritt 4 — Kabelbaum und Steckerbelegung](#schritt-4--kabelbaum-und-steckerbelegung)
- [Schritt 5 — Zusammenbau](#schritt-5--zusammenbau)
- [Inbetriebnahme](#inbetriebnahme)
- [Abgleich mit der Firmware](#abgleich-mit-der-firmware)
- [LED-Muster](#led-muster)

---

## Überblick

Das Gerät schaltet die sieben Leuchtenkreise eines Anhängers gegen Masse. Die
12 V liegen dauerhaft an allen Kanälen an (gemeinsame COM-Schiene), geschaltet
wird ausschließlich der Minuspol über die MOSFET-Seite der Platine.

> **Warum die Ausgänge trotzdem „aktiv HIGH" sind:** HIGH am GPIO steuert das
> Gate an, der MOSFET leitet, der Massepfad schließt sich, die Lampe brennt.
> Der Pegel bezieht sich auf den Steuereingang, nicht auf die Lastseite.

Die Platine hat **acht Kanäle**, die Firmware nutzt **sieben**. Der achte
bleibt als Reserve frei.

---

## Stückliste

| Teil | Wert / Typ | Bemerkung |
|---|---|---|
| Relais-/MOSFET-Platine | 8 Kanäle | mit ESP32-Modul (ESP32-WROOM) |
| R1 | 47 kΩ, ±5 % | gelb – violett – orange – gold |
| R2 | 10 kΩ, ±5 % | braun – schwarz – orange – gold |
| C1 *(optional)* | 100 nF | parallel zu R2, gegen Messrauschen |
| R3 | 220 Ω | Vorwiderstand Status-LED |
| LED | grün, 5 mm | Statusanzeige |
| Steckdose | 13-polig, ISO 11446 | Anhänger-Steckverbindung |
| Litze | 7 Adern + Masse | Längen siehe [Kabelbaum](#schritt-4--kabelbaum-und-steckerbelegung) |
| Schrauben | M5 × 30 mm | Gehäusemontage |

Werkzeug: Lötkolben, Seitenschneider, Multimeter mit Durchgangsprüfung.

---

## Schritt 1 — COM-Sammelschiene

![Unterseite mit verbundener COM-Schiene](hardware/01-com-sammelschiene.jpg)

Auf der **Unterseite** werden alle COM-Anschlüsse (gemeinsame 12 V Plus-Leitung)
zu einer durchgehenden Schiene verbunden. Sie führt die Versorgungsspannung
für alle acht Kanäle gemeinsam, sodass die Ausgänge später nur noch den
geschalteten Minuspol brauchen.

**Ausführung**

- Ausreichend starke Lötbrücke oder durchgehender Draht entlang der COM-Leiste.
- Keine Brücken zu benachbarten Leiterbahnen.
- Lötstellen gleichmäßig und mechanisch stabil ausführen — hier fließt der
  gesamte Laststrom aller Kanäle.

**Prüfen:** Vor dem Einsetzen der MOSFETs bzw. Relais mit dem Multimeter
(Durchgangsprüfung) sicherstellen, dass **alle** COM-Pins verbunden sind.

Ergebnis: eine gemeinsame Schiene, die später als Versorgungseingang
„+12 V IN" dient.

---

## Schritt 2 — Spannungsteiler für GPIO 34

Der Teiler bringt die Betriebsspannung auf ein für den ADC des ESP32 sicheres
Niveau.

```
  +12 V Sense ──[ R1 47 kΩ ]──┬──[ R2 10 kΩ ]── GND
                              │
                              └──────────────── GPIO 34
                              │
                             ─┴─  C1 100 nF (optional, parallel zu R2)
```

Teilungsverhältnis **1 : 5,7** — bei 12 V Eingang liegen rund **2,1 V** am
ADC-Pin, sauber innerhalb des 3,3-V-Bereichs.

| | |
|---|---|
| R1 | 47 kΩ — von der zu messenden Spannung zum Knotenpunkt |
| R2 | 10 kΩ — vom Knotenpunkt nach GND |
| Abgriff | Knotenpunkt → GPIO 34 |

![Widerstände nahe am ESP32](hardware/02-spannungsteiler.png)

**Vorgehen**

1. **Position:** beide Widerstände möglichst nah am ESP32-Modul, damit die
   ADC-Leitung kurz und störungsarm bleibt.
2. **Löten:** erst R1 (+12 V → Knotenpunkt), dann R2 (Knotenpunkt → GND).
   Anschlusspunkte vorher leicht verzinnen.
3. **Abgriff:** Knotenpunkt mit feinem Draht auf GPIO 34 führen.

![Abgriff auf GPIO 34](hardware/03-gpio34-abgriff.png)

> **GPIO 34 ist reiner Eingang** — er hat keine Ausgangstreiber und keine
> internen Pull-Widerstände. Genau richtig für die Messung, aber als Ausgang
> unbrauchbar.

**Prüfen**

| Messung | Erwartung |
|---|---|
| +12 V gegen GND | ≈ 57 kΩ |
| Knotenpunkt gegen GND | ≈ 10 kΩ |
| GPIO 34 bei 12 V Eingang | ≈ 2,1 V |

![Verdrahtung auf der Unterseite](hardware/04-verdrahtung-unterseite.png)

---

## Schritt 3 — Status-LED

![Grüne Status-LED](hardware/05-status-led.png)

Grüne 5-mm-LED als Statusanzeige:

- **Anode (+, langes Bein)** über **220 Ω** an den LED-GPIO
- **Kathode (–)** an **GND**

Die LED leuchtet, wenn der Pin auf HIGH geht.

> ⚠️ **Die Werkstattnotiz nennt GPIO 0 — das ist falsch.** Die Firmware
> benutzt **GPIO 2**, und GPIO 0 würde den Start verhindern. Begründung im
> Abschnitt [Abgleich mit der Firmware](#status-led-gpio-0-gegen-gpio-2).
> **Die LED gehört an GPIO 2.**

![Pinbeschriftung auf der Platine](hardware/06-pinbeschriftung.png)

---

## Schritt 4 — Kabelbaum und Steckerbelegung

![13-polige Steckdose, Rückansicht](hardware/07-steckerbelegung.png)

*Rückansicht (Lötseite) — die Nummerierung ist gegenüber der Steckseite
gespiegelt.*

| Ader | Farbe | Länge | Stift | Funktion (ISO 11446) |
|---|---|---|---|---|
| 1 | violett | 18 cm | **7** | Schlusslicht links |
| 2 | weiß | 16,5 cm | **5** | Schlusslicht rechts |
| 3 | orange | 15,5 cm | **1** | Blinker links |
| 4 | grau | 14 cm | **4** | Blinker rechts |
| 5 | violett ′ | 11,5 cm | **2** | Nebelschlussleuchte |
| 6 | weiß ′ | 10,5 cm | **8** | Rückfahrscheinwerfer |
| 7 | orange ′ | 10 cm | **6** | Bremsleuchte |
| Masse | braun | 20 cm | **3** | Masse für Stifte 1–8 |

Die gestaffelten Längen sorgen dafür, dass die Adern im Stecker fächerförmig
auslaufen und sich nicht gegenseitig verspannen.

> **Die Funktionsspalte ist abgeleitet, nicht gemessen.** Die Stiftnummern
> stammen aus der Werkstattnotiz, die Zuordnung zur Leuchte aus der
> Standardbelegung der 13-poligen Steckdose. Sie deckt sich genau mit den
> sieben Ausgängen der Firmware — **trotzdem vor dem ersten Einsatz
> durchklingeln.**

Zur Vollständigkeit die übrigen Stifte der Norm, die dieses Gerät nicht
belegt: **9** Dauerplus, **10** Ladeleitung, **11** Masse zu 10,
**12** reserviert, **13** Masse zu 9.

**Welcher Kanal an welche Ader gehört**, hängt davon ab, wie die Platine ihre
Kanäle auf die GPIOs führt. Maßgeblich ist die Tabelle `outputPins[]` in
[`src/main.cpp`](../src/main.cpp):

| GPIO | Leuchte | Leistung |
|---|---|---|
| 32 | Schlusslicht links | 10 W |
| 33 | Schlusslicht rechts | 10 W |
| 25 | Blinker links | 21 W |
| 26 | Blinker rechts | 21 W |
| 12 | Bremslicht | 42 W |
| 27 | Nebelschlussleuchte | 21 W |
| 14 | Rückfahrscheinwerfer | 16 W |

> ⚠️ **GPIO 12 ist ein Strapping-Pin** (MTDI) und bestimmt beim Einschalten
> die Flash-Spannung. Liegt er beim Start auf HIGH, bootet der ESP32 nicht
> zuverlässig. Die Beschaltung muss diesen Pin beim Einschalten sicher auf LOW
> ziehen — etwa über einen Pulldown am Gate.

---

## Schritt 5 — Zusammenbau

- Platine mit **M5 × 30 mm** Schrauben im Gehäuse verschrauben.
- Auf Abstand zwischen Lötseite und Gehäuseboden achten; die COM-Schiene trägt
  auf.
- Zugentlastung für den Kabelbaum vorsehen.
- Externen **Ein/Aus-Schalter** in die Versorgung legen. Die Firmware nutzt
  ihn als einzige Weckquelle aus dem Tiefschlaf, siehe
  [README → Akkuschutz](../README.md#akkuschutz-ruheabschaltung).

---

## Inbetriebnahme

Reihenfolge einhalten — Fehler fallen so früher und billiger auf.

1. **Ohne ESP32 und ohne Last:** COM-Schiene durchklingeln, Teiler nachmessen
   (57 kΩ bzw. 10 kΩ).
2. **Nur Versorgung, ohne Last:** 12 V anlegen, an GPIO 34 rund 2,1 V messen.
3. **ESP32 einsetzen, Firmware flashen:**
   ```bash
   pio run -t upload
   pio run -t uploadfs
   ```
4. **Ohne Lampen einschalten:** bootet er? Blinkt die Status-LED? Kommt der
   Access Point `TrailLightPro`?
5. **Ausgänge einzeln prüfen**, noch ohne Lampen, mit dem Multimeter gegen
   Masse — über die Weboberfläche oder direkt:
   ```bash
   curl "http://traillightpro.local/toggle?pin=0&state=1"
   curl "http://traillightpro.local/status"
   ```
6. **Lampen anschließen** und den Testlauf starten.

---

## Abgleich mit der Firmware

Beim Abgleich der Werkstattnotiz mit dem Quellcode sind zwei Abweichungen
aufgefallen.

### Status-LED: GPIO 0 gegen GPIO 2

**Die Notiz nennt GPIO 0, die Firmware benutzt GPIO 2:**

```cpp
#define STATUS_LED_PIN      2      // GPIO2
```

Das ist nicht bloß Geschmackssache. **GPIO 0 ist der Boot-Mode-Pin:** liegt er
beim Reset auf LOW, startet der ESP32 in den Download-Modus statt die Firmware
auszuführen. Eine LED mit 220 Ω von GPIO 0 nach GND klemmt den Pin auf ihre
Flussspannung von rund 2 V — der interne Pull-up kommt dagegen nicht an. Die
HIGH-Schwelle liegt bei etwa 2,5 V, der Pin wird also als LOW gelesen und das
Gerät **bootet bei jedem Einschalten in den Download-Modus**.

GPIO 2 ist ebenfalls ein Strapping-Pin, muss beim Start aber **LOW oder offen**
sein — eine LED nach Masse ist dort genau die richtige Beschaltung und auf
unzähligen Entwicklungsboards so ausgeführt.

**→ Die LED gehört an GPIO 2.** Dass das Gerät läuft, spricht dafür, dass sie
ohnehin dort hängt und die Notiz an dieser Stelle veraltet ist.

### Teilerfaktor: 5,7 gegen 6

Der Teiler aus 47 kΩ und 10 kΩ hat den Faktor **5,7**:

```
V_ein = V_adc × (47 + 10) / 10 = V_adc × 5,7
```

Firmware und Oberfläche rechnen aber mit **6**:

```cpp
html += String(batteryVoltage * 6, 2) + "V";     // src/main.cpp
`${(voltage * 6).toFixed(2)}V`                   // data/script.js
```

Die Anzeige liegt damit rund **5,3 % zu hoch**: bei tatsächlichen 11,97 V
zeigt sie 12,60 V. Ebenso verschieben sich die Prozentgrenzen. Mit dem echten
Faktor bedeuten die aktuellen Konstanten:

| Konstante | ADC | entspricht real |
|---|---|---|
| `VOLTAGE_MIN = 1.15` → 0 % | 1,15 V | **6,6 V** |
| `VOLTAGE_MAX = 2.10` → 100 % | 2,10 V | **12,0 V** |

Zwei Wege:

- **Firmware anpassen:** `* 6` durch `* 5.7` ersetzen (zwei Stellen) und
  `VOLTAGE_MIN` / `VOLTAGE_MAX` auf den tatsächlichen Akku auslegen. Für
  Blei 12 V wären etwa 11,8 V leer und 12,7 V voll sinnvoll — also
  `VOLTAGE_MIN = 2.07`, `VOLTAGE_MAX = 2.23`.
- **Hardware anpassen:** R1 auf **50 kΩ** ändern, dann stimmt der Faktor 6
  exakt.

Die 0-%-Schwelle bei 6,6 V ist für einen 12-V-Akku jedenfalls zu niedrig — die
Anzeige stünde bis weit in die Tiefentladung hinein im grünen Bereich.

> Welcher Akku verbaut ist, geht aus der Notiz nicht hervor. Die Werte oben
> sind deshalb als Rechnung angegeben, nicht als Empfehlung.

### Weitere Hinweise zur Messung

Der ADC des ESP32 ist ab Werk nicht linear, und die Umrechnung in der Firmware
ist die einfache Näherung `raw × 3,3 / 4095`. Für eine Tendenzanzeige reicht
das; auf ±0,1 V genau ist es nicht. Der optionale 100-nF-Kondensator parallel
zu R2 beruhigt die Messung spürbar.

---

## LED-Muster

Was die Status-LED anzeigt, nach Priorität geordnet — so wie es
`updateLedScene()` in [`src/main.cpp`](../src/main.cpp) tatsächlich auswertet:

| Muster | Bedeutung |
|---|---|
| langsam, 1 s an / 1 s aus | Fehler |
| schnell, 0,15 s an / aus | Akku kritisch (< 10 %) |
| lang + kurz, 1 s Pause | Akku niedrig (< 20 %) |
| Doppelpuls, 2 kurze Blinks | Access Point aktiv |
| mittelschnell, 0,25 s an / aus | verbindet sich mit dem WLAN |
| 1 kurzer Blink alle ~2 s | WLAN verbunden, Betrieb in Ordnung |
| langsam, 0,6 s an / 0,4 s aus | Start / Initialisierung |
| 3 × kurz, dann dauerhaft aus | geht in den Tiefschlaf |

Zwei Abweichungen gegenüber der Tabelle in der Werkstattnotiz:

- **Der Tiefschlaf ist neu** und stand dort noch nicht.
- **Der AP-Modus hat Vorrang vor „verbindet sich".** Im Access-Point-Betrieb
  meldet die Station dauerhaft `WL_DISCONNECTED`; würde man zuerst darauf
  prüfen, wäre das Doppelpuls-Muster nie zu sehen.

Die LED läuft mit 20 % PWM-Helligkeit (`LED_PWM_PERCENT`), damit sie im
Gehäuse nicht blendet.
