# Funktionen im Detail

[← zurück zur Startseite](../README.md)

- [Weboberfläche](#weboberfläche)
- [Testlauf](#testlauf)
- [Leistungsgrenze](#leistungsgrenze)
- [Ruheabschaltung](#ruheabschaltung)
- [Akkuanzeige](#akkuanzeige)
- [Fernbedienung](#fernbedienung)
- [Netzwerk](#netzwerk)
- [Status-LED](#status-led)
- [Grenzen](#grenzen)

## Weboberfläche

Eine einzige Seite, gemacht für den Daumen und für Tageslicht. Jede Leuchte hat ihre eigene Fläche und leuchtet eingeschaltet in ihrer echten Farbe. Die Nebelschlussleuchte ist zusätzlich schraffiert, damit du sie vom Bremslicht unterscheiden kannst.

- Tippen schaltet die Leuchte ein, noch einmal tippen wieder aus.
- Die Seite fragt den Zustand alle drei Sekunden ab. So siehst du auch, was die Fernbedienung geschaltet hat.
- Das Symbol neben dem Zahnrad schaltet auf **Vollbild** ohne Adresszeile. Die Seite merkt sich das, beim nächsten Mal genügt ein Tipp irgendwohin.
- Die Seite lädt nichts aus dem Internet, auch keine Schriften und Symbole.

Hinter dem Zahnrad liegen die Einstellungen in vier Reitern:

<p>
  <img src="ui-einstellungen.png" width="260" alt="Einstellungen, Reiter Gerät: Testdauer und Ruheabschaltung">
  &nbsp;
  <img src="ui-fernbedienung.png" width="260" alt="Einstellungen, Reiter Fernbedienung: Status, Suche und Tastenbelegung">
</p>

| Reiter | Inhalt |
|---|---|
| **Gerät** | Dauer des Testlaufs, Ruheabschaltung |
| **Verbindung** | WLAN suchen, Name und Passwort |
| **Fernbedienung** | koppeln, Status, Tastenbelegung |
| **Update** | installierte Version, neue Firmware hochladen |

## Testlauf

Schaltet alle sieben Leuchten nacheinander ein, jede für 3 Sekunden. Die Dauer stellst du von 1 bis 10 Sekunden ein. Der Knopf zeigt den Fortschritt und stoppt den Testlauf, wenn du noch einmal tippst.

Den Testlauf steuert die Seite im Browser. Lass das Handy also an, bis er durch ist.

## Leistungsgrenze

Zusammen dürfen höchstens **60 W** eingeschaltet sein. Wird es mehr, geht das Licht aus, das **am längsten brennt**, so lange, bis es wieder passt. Was du gerade eingeschaltet hast, bleibt an. Das gilt für Handy und Fernbedienung gleichermaßen.

Beispiel: Das Bremslicht brennt (42 W). Du schaltest beide Schlusslichter dazu (2 × 10 W). Das wären 62 W, also geht das Bremslicht aus.

| Leuchte | gerechnet mit |
|---|---|
| Schlusslicht links, rechts | je 10 W |
| Blinker links, rechts | je 21 W |
| Bremslicht | 42 W |
| Nebelschlussleuchte | 21 W |
| Rückfahrscheinwerfer | 16 W |

Bremslicht und Nebelschlussleuchte gehen deshalb nie gleichzeitig (63 W).

> [!NOTE]
> Das Gerät rechnet mit diesen festen Werten, es **misst** nichts. Einen Kurzschluss im Anhänger bemerkt es nicht, dafür ist die Sicherung da. Ändern kannst du die Grenze über `MAX_TOTAL_POWER` in [`src/main.cpp`](../src/main.cpp).

## Ruheabschaltung

Vergisst du das Ausschalten, würde der ESP32 weiter Strom ziehen, grob ein halbes Watt. Deshalb geht das Gerät nach **10 Minuten** ohne Bedienung schlafen. Einstellen kannst du 0 bis 120 Minuten, 0 heißt nie.

- Es zählt nur, was du wirklich tust: schalten, Taste drücken, Testlauf, speichern. Eine offene Seite auf dem Handy hält das Gerät nicht wach.
- Vor dem Einschlafen gehen alle Leuchten aus, die LED blinkt dreimal kurz.
- **Aufwecken:** Schalter aus und wieder ein.

## Akkuanzeige

Alle 30 Sekunden misst das Gerät die Akkuspannung. Unter 20 % gilt der Akku als niedrig, unter 10 % als kritisch. Das siehst du in der Weboberfläche und an der [Status-LED](#status-led).

> [!IMPORTANT]
> Es bleibt bei der Warnung, **abgeschaltet wird nicht**. Für ein Pack mit 3 Zellen kommt sie außerdem zu spät. Lade spätestens bei 50 % nach. Warum das so ist und wie du die Anzeige anpasst, steht unter [Hardware und Einbau](Einbau.md#akkuanzeige).

## Fernbedienung

Zwei Modelle werden unterstützt. Beide sind kleine Bluetooth-Fernbedienungen fürs Handy, mit Steuerkreuz und sieben Tasten:

| Name in der Suche | Besonderheit |
|---|---|
| `BLE-M3` | zwei untere Tasten nebeneinander |
| `Beauty-R1` | zwei untere Tasten übereinander, schläft schnell ein |

Welches Modell du hast, erkennt das Gerät beim Verbinden selbst. Ein unbekanntes Modell schaltet nichts, damit nicht die falsche Leuchte angeht.

Jede Taste ist frei belegbar. So ist es voreingestellt:

| Taste | Aktion |
|---|---|
| hoch | Schlusslichter ein |
| runter | Schlusslichter aus |
| links | Blinker links |
| rechts | Blinker rechts |
| Mitte | Bremslicht |
| untere Taste links (Beauty-R1: obere) | Nebelschlussleuchte |
| untere Taste rechts (Beauty-R1: untere) | Rückfahrscheinwerfer |

Zur Auswahl stehen außerdem *Schlusslichter umschalten*, *Warnblinker*, *Alles aus* und *keine Funktion*.

**Gut zu wissen**

- Nach dem Einschalten verbindet sich das Gerät von selbst. Schläft die Fernbedienung, probiert es das alle 5 bis 20 Sekunden wieder. Ein Tastendruck weckt sie.
- Der erste Druck auf die untere rechte Taste (Beauty-R1: untere) nach dem Verbinden wird verschluckt.
- Die obere der beiden unteren Tasten der Beauty-R1 reagiert mit 0,3 Sekunden Verzögerung. Sie sendet kein eigenes Signal und lässt sich nur daran erkennen, dass nichts mehr folgt.
- Reißt die Verbindung ab, bleiben eingeschaltete Leuchten an, bis die [Ruheabschaltung](#ruheabschaltung) greift.

[So koppelst du sie](Einrichtung.md#fernbedienung-koppeln)

## Netzwerk

Beim Einschalten sucht das Gerät 10 Sekunden lang dein WLAN.

- **Gefunden:** Du erreichst es unter `http://traillightpro.local` oder unter der Adresse, die der Router vergibt.
- **Nicht gefunden:** Es macht sein eigenes Netz auf, `TrailLightPro` mit der Adresse `http://192.168.4.1`. Dabei bleibt es bis zum nächsten Einschalten oder bis du neue WLAN-Daten speicherst.
- **Fällt das WLAN im Betrieb aus**, wartet es 30 Sekunden und macht dann ebenfalls sein eigenes Netz auf.

Eine Internetverbindung braucht es nie.

## Status-LED

Trifft mehreres zu, gewinnt die Zeile weiter oben.

| LED | Bedeutung |
|---|---|
| langsam, 1 s an und 1 s aus | Fehler, meist fehlt das Dateisystem |
| sehr schnell | Akku unter 10 % |
| lang, kurz | Akku unter 20 % |
| doppelt kurz, dann Pause | eigenes WLAN ist offen |
| schnell und gleichmäßig | verbindet sich mit deinem WLAN |
| ein kurzer Blitz alle 2 s | mit deinem WLAN verbunden |
| ruhig, etwas länger an als aus | startet |
| dreimal kurz, dann aus | geht schlafen |

## Grenzen

- **Kein Passwortschutz.** Wer das Gerät im Netz erreicht, kann alles: schalten, WLAN-Daten ändern, die Kopplung löschen und Firmware aufspielen. Das gespeicherte WLAN-Passwort steht lesbar im Quelltext der Seite.
- **Keine Strommessung.** Ob eine Lampe wirklich leuchtet, siehst nur du.
- **Die Blinker blinken nicht**, sie leuchten dauerhaft. Einen Blinktakt gibt es nicht, und die Oberfläche tut auch nicht so.
- **Der Lastabwurf arbeitet je Leuchte.** Er kann eines von zwei Schlusslichtern ausschalten und das andere anlassen.
- **Keine installierbare App.** Dafür verlangen die Browser eine verschlüsselte Verbindung, die ein Gerät im eigenen WLAN nicht bietet. Deshalb gibt es den Vollbild-Knopf. Am iPhone hilft „Zum Home-Bildschirm“.
