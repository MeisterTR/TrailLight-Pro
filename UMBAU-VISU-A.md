# Umbau der Weboberfläche — Richtung A „Signalbild"

> Arbeitsanleitung. Jede Leuchte bekommt ihre reale Lichtfarbe, eingeschaltet
> wird die Fläche hell und streut Licht. Kein Häkchen, kein Pulsieren.
>
> Stand: 2026-09-12 · geprüft gegen die laufende Instanz `traillightpro.local`
> (FW v2026.09.0106) · Ausgangspunkt: Commit `740df63`

---

## Auf einen Blick

| | |
|---|---|
| **Dateien** | `data/style.min.css`, `src/main.cpp`, `data/script.js` |
| **CSS neu** | 10,5 KB roh · **3,65 KB gzip** (alt: 7,26 KB, ungzippt ausgeliefert) |
| **Flash** | wird kleiner, sofern gzip ausgeliefert wird (Schritt 8) |
| **Aufwand** | Schritte 1–7 rund ein Abend, Schritt 8 eine halbe Stunde |
| **Rückweg** | `git checkout data/style.min.css src/main.cpp data/script.js` |

Das neue CSS liegt bereits als **`data/style.a.css`** im Repo und überschreibt
noch nichts.

---

## Checkliste

- [x] 1 · CSS einsetzen
- [x] 2 · Roboto-Link entfernen (`main.cpp` ~501)
- [x] 3 · Icon-Sprite einfügen (`main.cpp`, nach `<body>`)
- [x] 4 · Zahnrad als SVG (`main.cpp` ~516)
- [x] 5 · Testknopf + Fortschrittsleiste (`main.cpp` ~624)
- [x] 6 · Leuchtenart und Badge (`main.cpp` ~45 und ~630)
- [x] 7 · Zustandslogik invertieren (`script.js`)
- [ ] 8 · gzip ausliefern *(optional, größter Flash-Gewinn)* — offen
- [~] 9 · Am Gerät prüfen — Markup und Verhalten über HTTP geprüft, Optik am Handy offen

---

## 1 · CSS einsetzen

Das Stylesheet liegt als echte Datei im LittleFS — kein String in `main.cpp`,
also reicht Datei tauschen und Dateisystem flashen.

```bash
cp data/style.a.css data/style.min.css
```

```bash
pio run -t uploadfs
```

Das neue CSS ersetzt die bisherigen vier Schichten vollständig: das
minifizierte Material-Light-Theme, die zwei Flickschichten für die Dialoge
und den Dark-Theme-Override. Alle Farben stehen als Custom Properties in
einem `:root`-Block.

> **Hinweis zum Dateinamen:** `style.min.css` ist ab jetzt nicht mehr
> minifiziert, sondern kommentiert. Mit Schritt 8 spielt das keine Rolle mehr,
> weil gzip die Kommentare ohnehin wegkomprimiert.

---

## 2 · Roboto-Link entfernen

**`src/main.cpp`, Zeile ~501** — suche nach `googleapis`

```diff
-  <link href="https://fonts.googleapis.com/css2?family=Roboto&display=swap" rel="stylesheet">
```

Der Request scheitert, sobald das Gerät in einem WLAN ohne Internet hängt —
die Seite fällt dann still auf die Systemschrift zurück und sieht heute schon
so aus. Das neue CSS nimmt die Systemschrift bewusst (`--ff`).

---

## 3 · Icon-Sprite einfügen

**`src/main.cpp`**, direkt nach dem öffnenden `<body>`.

Das ist der Ersatz für die Material-Icons-Font, die nie geladen wurde —
deshalb standen im Einstellungsdialog wörtlich „wifi" und „battery_alert".
Sechs Stroke-Symbole, zusammen rund 850 B.

```html
<svg style="display:none"><defs>
<symbol id="i-wifi" viewBox="0 0 24 24"><path d="M2 8.5a16 16 0 0 1 20 0M5.5 12.5a11 11 0 0 1 13 0M9 16.5a6 6 0 0 1 6 0"/><path d="M12 20h.01"/></symbol>
<symbol id="i-bat" viewBox="0 0 24 24"><rect x="2" y="8" width="16" height="9" rx="2"/><path d="M21 11v3"/></symbol>
<symbol id="i-bt" viewBox="0 0 24 24"><path d="m7 7 10 10-5 4V3l5 4L7 17"/></symbol>
<symbol id="i-link" viewBox="0 0 24 24"><path d="M10 13a5 5 0 0 0 7 0l3-3a5 5 0 0 0-7-7l-1 1"/><path d="M14 11a5 5 0 0 0-7 0l-3 3a5 5 0 0 0 7 7l1-1"/></symbol>
<symbol id="i-search" viewBox="0 0 24 24"><circle cx="11" cy="11" r="7"/><path d="m20 20-3.5-3.5"/></symbol>
</defs></svg>
```

Dann jedes `<i class="material-icons">name</i>` ersetzen — betroffen sind
**Zeile ~542** (dynamisch zusammengebauter Chip) und **~549**
(`battery_full`):

```diff
-  <i class="material-icons">battery_full</i>
+  <svg class="ic"><use href="#i-bat"/></svg>
```

Die Zeile 542 baut den Icon-Namen als String zusammen:

```cpp
html += R"rawliteral(;"><i class="material-icons">)rawliteral";
```

Dort wird aus dem Namen eine Symbol-Referenz:

```cpp
html += R"rawliteral(;"><svg class="ic"><use href="#i-)rawliteral";
// ... Name ...
html += R"rawliteral("/></svg>)rawliteral";
```

Achte darauf, dass die übergebenen Namen zu den Symbol-IDs passen
(`wifi` → `#i-wifi`, `link` → `#i-link`).

> **Falle:** Das Styling muss am `<use>`-Host hängen (Klasse `.ic`), nicht auf
> einem umgebenden `<g>`. Geerbte CSS-Eigenschaften fließen in den
> Shadow-Tree, Attribute auf einem Elternelement nicht.

---

## 4 · Zahnrad als SVG

**`src/main.cpp`, Zeile ~516**

```diff
-    <button class="settings-btn" onclick="openSettings()">⚙️</button>
+    <button class="settings-btn" onclick="openSettings()" aria-label="Einstellungen">
+      <svg viewBox="0 0 24 24"><path d="M12 15.5A3.5 3.5 0 1 1 15.5 12 3.5 3.5 0 0 1 12 15.5zm7.4-2.5a7.6 7.6 0 0 0 0-2l2-1.6-2-3.4-2.4 1a7.6 7.6 0 0 0-1.7-1l-.4-2.5h-4l-.4 2.5a7.6 7.6 0 0 0-1.7 1l-2.4-1-2 3.4 2 1.6a7.6 7.6 0 0 0 0 2l-2 1.6 2 3.4 2.4-1a7.6 7.6 0 0 0 1.7 1l.4 2.5h4l.4-2.5a7.6 7.6 0 0 0 1.7-1l2.4 1 2-3.4z"/></svg>
+    </button>
```

Das Emoji rendert je nach Plattform unterschiedlich und passt stilistisch
nicht zum Rest.

---

## 5 · Testknopf und Fortschrittsleiste

**`src/main.cpp`, Zeile ~624**

```diff
-  <button class="button" id="testAllBtn" onclick="startTestMode()">Testmodus starten</button>
-  <div class="progress-container" id="progressContainer" style="display:none;">
+  <button class="testbtn" id="testAllBtn" onclick="startTestMode()">Testlauf starten</button>
+  <div class="progress-container" id="progressContainer">
     <div class="progress-bar" id="progressBar"></div>
   </div>
```

Zwei Dinge auf einmal:

**`class="button"` → `class="testbtn"`.** Der Testknopf trug dieselbe Klasse
wie die Leuchten und erbte dadurch deren LED und das Dreispaltenraster — in
der Vorschau saß ein roter Leuchtpunkt im Testknopf.

**`style="display:none"` raus.** Das Inline-Style überschreibt das CSS und
erzwingt beim Teststart einen Layoutsprung: alle sieben Buttons rutschen
44 px nach unten, genau wenn der Daumen schon unterwegs ist. Die neue Leiste
ist 6 px hoch und darf stehen bleiben.

Dazu in **`data/script.js`, Zeile 282 und 313**:

```diff
-  progressContainer.style.display = "block";
+  // Leiste bleibt sichtbar, nur die Breite wandert
```

```diff
-      progressContainer.style.display = "none";
+      progressBar.style.width = "100%";
```

---

## 6 · Leuchtenart und Badge

**`src/main.cpp`, Zeile 45** — drei Felder zur Struktur:

```diff
 struct OutputPin {
   uint8_t pin;
   const char* name;
   uint8_t activeState;
   float wattage;
+  const char* uiLabel;   // Kurzform für die Oberfläche
+  const char* uiClass;   // Leuchtenart -> Farbe
+  const char* uiBadge;   // amtliche Kennzeichnung
 };
```

**Zeile 52** — die Tabelle füllen:

```diff
 OutputPin outputPins[] = {
-  // Pin, Name, Active State, Leistung (W)
-  {32, "Schlusslicht links", HIGH, 10.0},
-  {33, "Schlusslicht rechts", HIGH, 10.0},
-  {25, "Blinker links", HIGH, 21.0},
-  {26, "Blinker rechts", HIGH, 21.0},
-  {12, "Bremslicht", HIGH, 42.0},
-  {27, "Nebelschlussleuchte", HIGH, 21.0},
-  {14, "Rückfahrscheinwerfer", HIGH, 16.0}
+  // Pin, Name, Active State, Leistung (W), UI-Label, UI-Klasse, Badge
+  {32, "Schlusslicht links",    HIGH, 10.0, "Schlusslicht", "",        "L"},
+  {33, "Schlusslicht rechts",   HIGH, 10.0, "Schlusslicht", "",        "R"},
+  {25, "Blinker links",         HIGH, 21.0, "Blinker",      "l-turn",  "L"},
+  {26, "Blinker rechts",        HIGH, 21.0, "Blinker",      "l-turn",  "R"},
+  {12, "Bremslicht",            HIGH, 42.0, "Bremslicht",   "l-brake", "S1"},
+  {27, "Nebelschlussleuchte",   HIGH, 21.0, "Nebelschluss", "l-fog",   "F"},
+  {14, "Rückfahrscheinwerfer",  HIGH, 16.0, "Rückfahr",     "l-rev",   "AR"}
 };
```

`name` bleibt unangetastet — die BLE-Tastenbelegung und die Dropdowns im
Einstellungsdialog hängen daran.

Die Badges sind die amtlichen Kennzeichnungen: **S1** Bremsleuchte,
**F** Nebelschlussleuchte, **AR** Rückfahrscheinwerfer. Für den Prüfer
lesbar, für alle anderen unauffällig.

**Zeile ~630** — die Schleife, die die Buttons baut:

```diff
   for (size_t i = 0; i < pinCount; i++) {
-    html += "<button class=\"button\" id=\"btn" + String(i) + "\" onclick=\"togglePin(" + String(i) + ")\">";
-    html += outputPins[i].name;
-    html += "</button>\n";
+    html += "<button class=\"button ";
+    html += outputPins[i].uiClass;
+    html += "\" id=\"btn" + String(i) + "\" onclick=\"togglePin(" + String(i) + ")\">";
+    html += outputPins[i].uiLabel;
+    html += "<b>";
+    html += outputPins[i].uiBadge;
+    html += "</b></button>\n";
   }
```

### Welche Farbe woher kommt

Jede Leuchtenart setzt nur zwei Variablen, `--c` (Kern, eingeschaltet) und
`--d` (tiefgedimmt, für Kontur und ausgeschaltete LED):

| Klasse | Leuchte | Kern | Begründung |
|---|---|---|---|
| *(keine)* | Schlusslicht | `#C9302A` | gedämpftes Rot |
| `l-brake` | Bremslicht | `#FF3B21` | heller als Schlusslicht — wie in echt |
| `l-turn` | Blinker | `#FFA412` | ECE-Amber, **statisch** |
| `l-fog` | Nebelschluss | `#E12B2B` | plus Schraffur |
| `l-rev` | Rückfahrscheinwerfer | `#E9F1FF` | kaltweiß |

Die Luminanz folgt der realen Lichtstärke. Der Nebelschluss bekommt
zusätzlich eine Schraffur, weil er als einzige Warnfunktion nicht allein über
den Rotton von Brems- und Schlusslicht unterscheidbar sein darf.

> **Nachtrag 2026-09-12 — der Blinker blinkt nicht.**
> Die ursprüngliche Fassung ließ `.l-turn.on` mit 75/min blinken. Das ist
> wieder raus: die Ausgänge sind reine Relais, die Firmware erzeugt keinen
> Blinktakt. Eine blinkende Fläche hätte einen Zustand behauptet, den das
> Gerät gar nicht hat, und verwirrt beim Prüfen mehr als sie hilft. Am
> Kontrollgerät zählt, ob die Leitung geschaltet ist — das sagt die volle
> Fläche. Unterschieden wird der Blinker allein über sein Amber.
> Entfallen sind damit `@keyframes blink`, `blinkLed`, `blinkBadge` und die
> zugehörige `prefers-reduced-motion`-Ausnahme.

---

## 7 · Zustandslogik invertieren

Der Ruhezustand ist ab jetzt „aus". Damit verschwindet der Einschalt-Flash
beim Laden — bisher kamen die Buttons ohne `.off` vom Server und `.button`
war per Default violett, also die An-Farbe. Ein bis zwei Sekunden lang zeigte
ein Prüfgerät alle sieben Leuchten als an.

**`data/script.js`, Zeilen 81/83 (togglePin) und 126/128 (Status-Poll):**

```diff
-  btn.classList.remove('off');
-  btn.classList.add('off');
+  btn.classList.add('on');
+  btn.classList.remove('on');
```

oder an beiden Stellen kompakt:

```js
btn.classList.toggle('on', !!state);
btn.setAttribute('aria-pressed', state ? 'true' : 'false');
```

**Zeilen 292, 307, 321 (Testmodus):** `'active'` ebenfalls durch `'on'`
ersetzen.

```diff
-  btn.classList.remove('active');
+  btn.classList.remove('on');
```

Danach sieht eine Leuchte gleich aus, egal ob sie manuell oder vom Testlauf
geschaltet wurde. Bisher waren das zwei verschiedene Zustandssprachen für
denselben Zustand. Die Regeln `.button.active`, das `::after` mit dem Häkchen
und die `pulse`-Animation entfallen ersatzlos — der Puls animierte
`transform` auf einem Element mit `box-shadow` und repaintete jeden Frame.

**Testknopf während des Laufs** (`startTestMode` / `stopTestMode`):

```js
testAllBtn.classList.add('running');
testAllBtn.textContent = 'Stoppen';
```

---

## 8 · gzip ausliefern *(optional)*

Der größte Flash-Gewinn im ganzen Umbau, und keine UI-Regression möglich.

```bash
gzip -9 -c data/style.min.css > style.css.gz && xxd -i style.css.gz > include/css_gz.h
```

```cpp
server.sendHeader("Content-Encoding", "gzip");
server.send_P(200, "text/css", (const char*)style_css_gz, style_css_gz_len);
```

10,5 KB → **3,65 KB**. Dasselbe lohnt für `script.js` (24,5 KB). Einmal `xxd`
von Hand, kein Build-Step, kein npm.

---

## 9 · Am Gerät prüfen

```bash
pio run -t upload && pio run -t uploadfs
```

- [ ] Beim Laden ist **keine** Leuchte violett oder hell — der Ruhezustand ist aus
- [ ] Alle sieben passen ohne Scrollen auf den Screen
- [x] Blinker leuchtet **statisch** amber — kein Blinktakt (siehe unten)
- [ ] Bremslicht ist sichtbar heller als Schlusslicht
- [ ] Nebelschluss zeigt die Schraffur
- [ ] Im Einstellungsdialog stehen Symbole, nicht „wifi" und „battery_alert"
- [ ] Teststart verschiebt die Buttons nicht mehr nach unten
- [ ] Testlauf und manuelles Schalten sehen gleich aus

---

## Was dieser Umbau **nicht** löst

Bewusst außen vor, damit der Schritt überschaubar bleibt:

- **Tap ohne Rückmeldung.** `togglePin` wartet auf den nächsten Status-Poll.
  Beim Test antwortete `/status` nach einem Tap weiterhin `[0,0,0,0,0,0,0]`,
  ohne dass die Oberfläche etwas anzeigte — man tippt dann nochmal, und bei
  einem Toggle heißt das: an und sofort wieder aus. Optimistisch umschalten
  und bei Fehler zurücknehmen:

  ```js
  function togglePin(id){
    const b = document.getElementById('btn'+id);
    const on = b.classList.toggle('on');
    fetch('/toggle?pin='+id+'&state='+(on?1:0))
      .catch(() => b.classList.toggle('on'));
  }
  ```

- **Batterie zeigt 0 %**, der Chip im Dialog „0.00 V". Bis ein plausibler Wert
  anliegt „—" statt „0 %", und Volt statt Prozent — 12,4 V sagt einem Prüfer
  mehr als ein Prozentwert.

- **Dialog ohne Backdrop.** Über leuchtenden Buttons wirkt das unruhig; in der
  Vorschau schien der Bremslicht-Glow neben dem Dialog durch. Ein
  `.modal-backdrop` mit `background:#000a` fängt das ab.

- **WLAN-Passwort im Klartext.** Steht als `value` im ausgelieferten HTML und
  ist mit „Quelltext anzeigen" lesbar — im Access-Point-Modus zum Einrichten
  besonders unschön. Stattdessen leer ausliefern und serverseitig nur bei
  nichtleerer Eingabe überschreiben.

- **Das Einstellungs-Modal** trägt WLAN, Testdauer, BLE-Pairing und sieben
  Tastenbelegungen in einem einzigen scrollenden Dialog. Gehört auf eine
  eigene `/setup`-Seite — das nimmt zugleich Markup von der Hauptseite, die
  am häufigsten geladen wird.

---

## Nächster Schritt: Richtung B

Falls das Scrollen weiter stört: **B (Heckraster)** setzt auf denselben
Farb-Tokens auf, die dieser Umbau einführt. Zwei Spalten in der Anordnung,
die man am Anhänger sieht, plus eine feste Leiste unten mit Testlauf und
„Alles aus". Die Arbeit von heute ist dafür nicht umsonst.
