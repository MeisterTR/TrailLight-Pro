# Wie die Weboberfläche aufs Gerät kommt

Seit dem Umbau vom 15.09.2026 liegen CSS und JavaScript **in der Firmware**,
nicht mehr im Dateisystem. Damit besteht ein vollständiges Update aus einer
einzigen Datei — und genau darauf setzt die Aktualisierung über die
Weboberfläche auf: hochgeladen wird die `firmware.bin`, sonst nichts.
(Siehe [Firmware aktualisieren](README.md#firmware-aktualisieren).)

Ohne den Umbau ginge das gar nicht. Zwei App-Slots für OTA passen nur mit
`min_spiffs.csv` ins 4-MB-Flash, und dort bleiben 128 KB für das
Dateisystem — die Oberfläche hätte darin keinen Platz mehr.

---

## Der Weg

```
web/style.min.css ─┐
                   ├─ tools/gzip_assets.py ─▶ include/web_assets.h ─▶ Compiler ─▶ firmware.bin
web/script.js     ─┘

data/logo-192.png ─────────────────────────────────── mkspiffs ──▶ spiffs.bin
```

| Verzeichnis | Inhalt | Kommt aufs Gerät mit |
|---|---|---|
| `web/` | Quellen zum Bearbeiten | gar nicht — wird übersetzt |
| `include/web_assets.h` | erzeugt, gzip als Byte-Arrays | `firmware.bin` |
| `data/` | nur noch `logo-192.png` | `spiffs.bin` |

`include/web_assets.h` steht in `.gitignore` — die Datei wird bei jedem Build
aus `web/` erzeugt und gehört nicht ins Repo.

---

## Alltag

**Etwas an der Oberfläche ändern:**

```bash
# web/style.min.css oder web/script.js bearbeiten, dann:
pio run -t upload
```

Der Pre-Hook packt die Datei, schreibt den Header neu, der Compiler baut sie
ein. Rund 8 Sekunden, wenn sich nichts geändert hat; 10 bis 15, wenn der
Header tatsächlich neu geschrieben wurde und `main.cpp` deshalb neu übersetzt
werden muss.

**`uploadfs` brauchst du nur noch**, wenn du das Logo austauschst.

**Das Script von Hand laufen lassen** (etwa um die Größen zu sehen):

```bash
python tools/gzip_assets.py
```

---

## Warum nicht im Dateisystem

Alles im SPIFFS braucht ein eigenes `spiffs.bin` und damit einen zweiten
Upload — am Handy, im AP-Modus, in der richtigen Reihenfolge. Genau das sollte
weg.

Der zweite Grund ist die Auslieferung selbst: `beginResponse_P()` liest die
Bytes direkt aus dem Flash. Anders als bei `generatePage()`, das seine ~9 KB
per `String` im Heap zusammensetzt, kostet das praktisch kein RAM.

---

## Zahlen

| | |
|---|---|
| `script.js` | 34.905 → **10.258 B** (70 % gespart) |
| `style.min.css` | 11.643 → **4.337 B** (62 % gespart) |
| `firmware.bin` | **1.217.232 B** |
| App-Slot (`min_spiffs.csv`) | 1.966.080 B, Auslastung **61,9 %** |
| SPIFFS-Nutzdaten | nur noch `logo-192.png`, **15.876 B** von 131.072 |

Der Zuwachs der Firmware entspricht genau den beiden gzip-Blöcken. Im fertigen
Image sind sie nachweisbar — eine Suche nach der gzip-Signatur findet exakt
zwei Treffer.

---

## Zwei Details, die leicht Ärger machen

**Der Header wird nur bei echter Inhaltsänderung geschrieben.** Er hängt an
`main.cpp`; würde ihn jedes Script-Lauf anfassen, käme nach jedem Build ein
vollständiger Neubau obendrauf. Das Script vergleicht deshalb den erzeugten
Text mit dem vorhandenen und schreibt nur bei Unterschied. Ein `touch` auf die
CSS löst also keinen Rebuild aus — nur eine inhaltliche Änderung tut das.

**`gzip.compress(..., mtime=0)`.** Ohne das steckt der Zeitstempel im
gzip-Kopf, die Ausgabe unterscheidet sich bei jedem Lauf, und der Header würde
permanent als geändert gelten.

---

## Wenn die Oberfläche alt aussieht

Alte `script.js.gz` und `style.min.css.gz` aus der Zeit vor dem Umbau sind
kein Thema mehr: mit dem Wechsel auf `min_spiffs.csv` ist das Dateisystem
ohnehin von `0x310000` nach `0x3D0000` gewandert, der alte Bereich liegt
jetzt mitten in `app1`. `handleCSS` und `handleScript` fragen das
Dateisystem überdies gar nicht mehr.

Zeigt der Browser trotzdem die alte Optik, liegt es an seinem Zwischenspeicher.
Die Antworten tragen zwar `Cache-Control: no-cache`, aber eine Seite, die vor
dem Umbau geladen wurde, kann noch mit alten Regeln im Speicher liegen — ein
harter Reload hilft.

---

## Erledigt

- **`include/logo.h`** ist nicht mehr eingebunden. Die Annahme, der Linker
  werfe das ungenutzte `logo_src` ohnehin hinaus, war **falsch**: ein
  globales `const char[]` ohne `static` hat externe Bindung und wurde
  mitgelinkt. Das Entfernen des einen `#include` hat **110.648 Byte**
  gespart — nachgemessen am Flash-Verbrauch vorher und nachher. Die Datei
  selbst liegt weiterhin im Repo.
- **`logo-512.png`** ist raus. Es machte 71,8 KB des SPIFFS aus und wurde nur
  vom Manifest referenziert, für einen PWA-Installationsweg, den das Gerät
  ohne HTTPS gar nicht anbieten kann. Mit `min_spiffs.csv` stehen nur noch
  128 KB zur Verfügung — es hätte nicht mehr hineingepasst.
- **Am Gerät geprüft.** Ausgeliefert werden 4.337 B CSS und 10.258 B JS mit
  `Content-Encoding: gzip`, entpackt byteidentisch zu den Quellen in `web/`
  (gleiche SHA-1). Zehn gleichzeitige Seitenabrufe liefern jetzt zehnmal
  HTTP 200, vorher waren drei davon 503 — die Assets belasten den Heap nicht
  mehr.

## Offen

- **Die Logos ließen sich ebenfalls einbetten.** Dann entfiele die
  SPIFFS-Partition ganz, und mit ihr der zweite Upload beim Erstflashen.

Der Hintergrund stand im Code-Review vom 13.09.2026, Befunde 27 (Heap-Aufbau
der HTML-Seite) und 41 (tote Reste). Die Datei ist inzwischen entfernt, ihr
Inhalt steht in Commit `40fb0f1`.
