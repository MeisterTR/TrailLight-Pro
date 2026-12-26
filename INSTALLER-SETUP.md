# Web-Installer einrichten

[← zurück zu Technik und Entwicklung](docs/Entwicklung.md)

Ziel: Ein Release in diesem Repo baut Firmware und Dateisystem und
legt sie im öffentlichen Repo `TrailLight-Pro-installer` ab. Wer die Firmware aufspielen
will, geht auf eine Webseite, steckt USB an und klickt einmal.

Dort liegen nur die Seite und die fertigen Binaries, der Quellcode bleibt in
diesem Repo.

> **Das ist kein OTA.** Web Serial läuft über USB-Kabel, in Chrome oder Edge
> am Rechner. Es ersetzt den Erst-Flash, nicht das Update über WLAN. Beides
> ergänzt sich: Der Partitionswechsel, den OTA voraussetzt, braucht ohnehin
> einmal das Kabel — und genau das macht der Installer für jeden zum Klick.

---

## Einmalige Einrichtung

### 1 · Öffentliches Repo anlegen

Auf GitHub ein neues, **öffentliches** Repo `TrailLight-Pro-installer` anlegen — leer,
ohne README. Es nimmt nur die Installer-Seite und die Binaries auf.

Heißt es anders, muss `INSTALLER_REPO` in
[.github/workflows/installer.yml](.github/workflows/installer.yml) angepasst
werden.

### 2 · Token erzeugen

Die Action in diesem Repo muss in das andere pushen dürfen. Dafür braucht sie
ein Token — der eingebaute `GITHUB_TOKEN` reicht nur für das eigene Repo.

GitHub → Settings → Developer Settings → **Fine-grained personal access
tokens** → *Generate new token*:

| Feld | Wert |
|---|---|
| Name | `TrailLight Pro Installer Deploy` |
| Repository access | *Only select repositories* → `TrailLight-Pro-installer` |
| Permissions → Contents | **Read and write** |
| Expiration | so lang wie vertretbar — danach schlägt die Action fehl |

Token kopieren, dann **in diesem Repo** unter Settings → Secrets and variables
→ Actions → *New repository secret* ablegen:

- Name: `INSTALLER_TOKEN`
- Wert: das Token

### 3 · Ersten Lauf auslösen

In diesem Repo → Actions → *Installer veröffentlichen* → **Run workflow**.
Das baut einmal ohne Release und füllt das Installer-Repo.

> **Diese Reihenfolge ist wichtig.** Ein frisch angelegtes, leeres Repo hat
> noch keinen einzigen Branch — und ohne Branch bietet Pages nichts zur
> Auswahl an. Erst der Lauf erzeugt `main`, danach lässt sich Pages
> einschalten.

### 4 · Pages aktivieren

Im Repo `TrailLight-Pro-installer` → Settings → Pages:

- Source: *Deploy from a branch*
- Branch: `main`, Ordner `/ (root)`

Die Seite liegt danach unter `https://<dein-Name>.github.io/TrailLight-Pro-installer/`, bei mir also unter <https://meistertr.github.io/TrailLight-Pro-installer/>.

> Pages braucht ein paar Minuten bis zum ersten Deploy. HTTPS ist Pflicht,
> weil Browser den seriellen Zugriff sonst verweigern — Pages liefert das
> automatisch.

---

## Ablauf bei jedem Release

1. `FW_VERSION` in [src/main.cpp](src/main.cpp) hochzählen — **auf einen
   runden Zehner**, wenn dieser Stand veröffentlicht werden soll
   (`…0320`, `…0330`, …); sonst auf eine beliebige Zwischennummer
2. Committen und auf `main` pushen

Mehr ist es nicht — Tag, Release-Text und Installer entstehen im Lauf. Was
dabei passiert, steht in
[Release veröffentlichen](docs/Entwicklung.md#release-veröffentlichen).

Der Tag wird aus `FW_VERSION` gesetzt, nicht umgekehrt. Gibt es ihn schon,
passiert beim Push nichts weiter — etwa bei einem Doku-Commit nach dem
Release. Von Hand angestoßen bricht der Lauf dagegen ab, bevor irgendetwas
gebaut wird: Dann wurde ausdrücklich ein Release verlangt, und zwei
verschiedene Binaries unter einer Nummer kann die Update-Funktion im Gerät
nicht auseinanderhalten.

> Ein von Hand auf GitHub angelegtes Release funktioniert weiterhin — der
> Installer-Workflow hört nach wie vor auf `release: published`. Dann fehlen
> allerdings der erzeugte Text und die Sperre gegen doppelte Nummern.

---

## Aufbau des Installer-Repos

```
/
├─ index.html            aus installer-page/index.html
├─ manifest.json         zeigt auf die neueste Version
├─ versions.json         { "latest": "...", "versions": [...] }
├─ 2026.09.0212/
│  ├─ manifest.json
│  ├─ bootloader.bin
│  ├─ partitions.bin
│  ├─ boot_app0.bin
│  ├─ firmware.bin
│  └─ spiffs.bin
└─ 2026.09.0106/
   └─ …
```

Rund 2,3 MB je Version. Pages erlaubt 1 GB, das reicht für Jahre.

Soll eine alte Version verschwinden, im Installer-Repo den Ordner löschen und
`versions.json` entsprechend kürzen — oder einmal die Action laufen lassen,
sie schreibt die Liste aus den vorhandenen Ordnern neu.

---

## Lokal ausprobieren

Ohne GitHub, um die Seite zu prüfen:

```bash
pio run -e lolin32 && pio run -e lolin32 -t buildfs
```

```bash
python tools/make_installer.py --repo ../TrailLight-Pro-installer-test
```

Dann `installer-page/index.html` dorthin kopieren und einen Server starten —
über `file://` scheitern die `fetch`-Aufrufe:

```bash
python -m http.server 8765 --directory ../TrailLight-Pro-installer-test
```

Zum echten Flashen muss die Seite über HTTPS laufen. `http://localhost` gilt
den Browsern aber als sicher, der Install-Button funktioniert also auch hier.

---

## Wie die Offsets zustande kommen

[tools/make_installer.py](tools/make_installer.py) liest die Partitionstabelle,
die in `platformio.ini` unter `board_build.partitions` steht, und nimmt die
Offsets von dort. Nichts ist hart kodiert.

Aktuell (`min_spiffs.csv`, zwei App-Slots für OTA):

| Datei | Offset |
|---|---|
| `bootloader.bin` | `0x1000` |
| `partitions.bin` | `0x8000` |
| `boot_app0.bin` | `0xE000` |
| `firmware.bin` | `0x10000` (app0; app1 liegt bei `0x1F0000`) |
| `spiffs.bin` | `0x3D0000` |

Der Installer schreibt immer nach `app0`. Welcher Slot danach läuft,
entscheidet `otadata` — nach einem Erst-Flash ist das `app0`.

Drei Werte stehen nicht in der Tabelle, weil sie dem Bootvorgang vorausgehen
und im Script festliegen: Bootloader (`0x1000`), Partitionstabelle (`0x8000`)
und `boot_app0.bin` (`0xE000`). Sie gelten für den klassischen ESP32; ein
ESP32-S3 oder -C3 hätte den Bootloader bei `0x0`.

---

## Wenn etwas klemmt

**Action bricht beim Push ab** — Token abgelaufen oder ohne *Contents: write*
auf `TrailLight-Pro-installer`. Neu erzeugen und `INSTALLER_TOKEN` ersetzen.

**Seite zeigt „keine Version"** — `versions.json` fehlt. Die Action einmal
manuell laufen lassen.

**Button bleibt grau** — Firefox oder Safari, oder ein Handy. Web Serial gibt
es nur in Chrome und Edge am Rechner.

**Kein Port im Auswahldialog** — USB-Seriell-Treiber fehlt (CP2102 bei Silicon
Labs, CH340 bei WCH) oder es steckt ein reines Ladekabel ohne Datenleitungen.

**Flashen bricht mittendrin ab** — meist das Kabel. Manche Boards brauchen
außerdem gedrückte BOOT-Taste beim Verbindungsaufbau.

---

## Verhältnis zum Update über WLAN

Der Installer löst den Erst-Flash, die Update-Funktion im Gerät alles
danach. Beide brauchen einander: Der Wechsel auf `min_spiffs.csv` — die
Voraussetzung für OTA überhaupt — lässt sich selbst nicht over-the-air
einspielen, weil das neue Abbild in eine Partition müsste, die es auf dem
alten Schema noch nicht gibt.

Ist das Schema einmal drauf, braucht es kein Kabel mehr:
[Updates](docs/Einrichtung.md#updates).
