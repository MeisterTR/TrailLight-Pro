"""Packt die Weboberflaeche gzip-komprimiert ins Dateisystem-Verzeichnis.

Wird von platformio.ini als `extra_scripts` vor jedem Build ausgefuehrt und
laeuft auch von Hand:

    python tools/gzip_assets.py

Warum der Umweg: AsyncFileResponse liefert automatisch `pfad + ".gz"` mit
`Content-Encoding: gzip` aus -- aber nur, wenn die unkomprimierte Datei
FEHLT (WebResponses.cpp:511). Beide nebeneinander im SPIFFS hiesse also:
doppelter Platzbedarf und trotzdem ungepackte Auslieferung.

Deshalb liegen die Quellen in web/ und nur die .gz-Fassung wandert nach
data/. Die Logos bleiben unberuehrt -- PNG ist bereits komprimiert.
"""

import gzip
import os

# PlatformIO fuehrt Extra-Skripte ueber SCons aus -- dort gibt es kein
# __file__, dafuer aber die Build-Umgebung. Von Hand gestartet ist es
# umgekehrt.
try:
    Import("env")                                   # noqa: F821
    PROJEKT = env.subst("$PROJECT_DIR")             # noqa: F821
except Exception:
    PROJEKT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

QUELLE = os.path.join(PROJEKT, "web")
ZIEL   = os.path.join(PROJEKT, "data")

# Nur diese wandern gepackt ins Dateisystem. style.a.css ist die
# Design-Vorlage und wird bewusst NICHT mitgeflasht.
DATEIEN = ["script.js", "style.min.css"]


def packen():
    if not os.path.isdir(QUELLE):
        return
    os.makedirs(ZIEL, exist_ok=True)

    for name in DATEIEN:
        src = os.path.join(QUELLE, name)
        dst = os.path.join(ZIEL, name + ".gz")
        if not os.path.isfile(src):
            print("gzip_assets: %s fehlt, uebersprungen" % name)
            continue

        # Nur neu packen, wenn die Quelle juenger ist.
        if os.path.isfile(dst) and os.path.getmtime(dst) >= os.path.getmtime(src):
            continue

        with open(src, "rb") as fh_in:
            roh = fh_in.read()
        # mtime=0: sonst aendert sich die .gz bei jedem Lauf und das
        # Dateisystem-Image waere nie identisch.
        with gzip.GzipFile(dst, "wb", compresslevel=9, mtime=0) as fh_out:
            fh_out.write(roh)

        print("gzip_assets: %-16s %6d -> %5d B  (%d %%)"
              % (name, len(roh), os.path.getsize(dst),
                 100 - os.path.getsize(dst) * 100 // max(1, len(roh))))

    # Eine unkomprimierte Fassung in data/ wuerde die .gz aushebeln.
    for name in DATEIEN:
        stoerend = os.path.join(ZIEL, name)
        if os.path.isfile(stoerend):
            os.remove(stoerend)
            print("gzip_assets: %s aus data/ entfernt (haette .gz verdeckt)" % name)


packen()
