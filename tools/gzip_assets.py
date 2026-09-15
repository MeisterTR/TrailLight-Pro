"""Packt die Weboberflaeche gzip-komprimiert in einen C-Header.

Wird von platformio.ini als `extra_scripts` vor jedem Build ausgefuehrt und
laeuft auch von Hand:

    python tools/gzip_assets.py

Warum ein Header und nicht das Dateisystem: Alles, was im SPIFFS liegt,
braucht ein eigenes `spiffs.bin` und damit einen zweiten Upload. Als
einkompilierte Konstante wandert die Oberflaeche dagegen in dieselbe
Partition wie der Code -- ein Firmware-Update genuegt.

`beginResponse_P()` liest die Bytes direkt aus dem Flash, es wird nichts in
den Heap kopiert. Den Header `Content-Encoding: gzip` setzt main.cpp selbst;
die Automatik von AsyncFileResponse gilt nur fuer Dateien.

Im SPIFFS bleiben nur die Logos -- PNG ist bereits komprimiert und aendert
sich praktisch nie.
"""

import gzip
import os
import re

# PlatformIO fuehrt Extra-Skripte ueber SCons aus -- dort gibt es kein
# __file__, dafuer aber die Build-Umgebung. Von Hand gestartet ist es
# umgekehrt.
try:
    Import("env")                                   # noqa: F821
    PROJEKT = env.subst("$PROJECT_DIR")             # noqa: F821
except Exception:
    PROJEKT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

QUELLE = os.path.join(PROJEKT, "web")
DATEN  = os.path.join(PROJEKT, "data")
HEADER = os.path.join(PROJEKT, "include", "web_assets.h")

# Nur diese wandern in den Header. style.a.css ist die Design-Vorlage und
# gehoert nicht aufs Geraet.
DATEIEN = ["script.js", "style.min.css"]


def bezeichner(name):
    """script.js -> SCRIPT_JS_GZ"""
    return re.sub(r"[^A-Z0-9]", "_", name.upper()) + "_GZ"


def als_array(rohbytes, pro_zeile=16):
    zeilen = []
    for start in range(0, len(rohbytes), pro_zeile):
        block = rohbytes[start:start + pro_zeile]
        zeilen.append("  " + ",".join("0x%02x" % b for b in block))
    return ",\n".join(zeilen)


def header_bauen():
    teile = [
        "// Erzeugt von tools/gzip_assets.py aus web/ -- nicht von Hand aendern.",
        "// Inhalt: die gzip-gepackte Weboberflaeche als Flash-Konstanten.",
        "#pragma once",
        "",
        "#include <stdint.h>",
        "#include <pgmspace.h>",
        "",
    ]
    fehlend = []

    for name in DATEIEN:
        pfad = os.path.join(QUELLE, name)
        if not os.path.isfile(pfad):
            fehlend.append(name)
            continue

        with open(pfad, "rb") as fh:
            roh = fh.read()
        # mtime=0: sonst unterscheidet sich die Ausgabe bei jedem Lauf und
        # der Header wuerde staendig einen Rebuild ausloesen.
        gepackt = gzip.compress(roh, compresslevel=9, mtime=0)

        sym = bezeichner(name)
        teile.append("// %s: %d -> %d B (%d %% gespart)"
                     % (name, len(roh), len(gepackt),
                        100 - len(gepackt) * 100 // max(1, len(roh))))
        teile.append("const uint8_t %s[] PROGMEM = {" % sym)
        teile.append(als_array(gepackt))
        teile.append("};")
        teile.append("const uint32_t %s_LEN = %d;" % (sym, len(gepackt)))
        teile.append("")

        print("gzip_assets: %-16s %6d -> %5d B  (%d %%)"
              % (name, len(roh), len(gepackt),
                 100 - len(gepackt) * 100 // max(1, len(roh))))

    for name in fehlend:
        print("gzip_assets: %s fehlt in web/ -- uebersprungen" % name)

    return "\n".join(teile) + "\n"


def schreiben(inhalt):
    """Nur bei echter Aenderung schreiben.

    Der Header haengt an main.cpp: wuerde er bei jedem Lauf neu geschrieben,
    kaeme nach jedem Build ein vollstaendiger Neubau von main.cpp obendrauf.
    """
    if os.path.isfile(HEADER):
        with open(HEADER, "r", encoding="utf-8") as fh:
            if fh.read() == inhalt:
                return False

    os.makedirs(os.path.dirname(HEADER), exist_ok=True)
    with open(HEADER, "w", encoding="utf-8") as fh:
        fh.write(inhalt)
    return True


def data_bereinigen():
    """CSS und JS aus dem Dateisystem entfernen.

    Sie liegen jetzt im Header. Blieben sie zusaetzlich im SPIFFS, waeren sie
    doppelt im Flash -- und nach einem Firmware-Update wuerde die alte
    Fassung dort die neue ueberdauern, falls jemand den Auslieferungsweg
    wieder auf das Dateisystem umstellt.
    """
    entfernt = []
    for name in DATEIEN:
        for kandidat in (name, name + ".gz"):
            pfad = os.path.join(DATEN, kandidat)
            if os.path.isfile(pfad):
                os.remove(pfad)
                entfernt.append(kandidat)
    if entfernt:
        print("gzip_assets: aus data/ entfernt: %s" % ", ".join(entfernt))
        print("gzip_assets: einmal 'pio run -t uploadfs' ausfuehren, damit das"
              " Geraet sie auch loswird")


if not os.path.isdir(QUELLE):
    print("gzip_assets: web/ fehlt -- nichts zu tun")
else:
    if schreiben(header_bauen()):
        print("gzip_assets: include/web_assets.h aktualisiert")
    else:
        print("gzip_assets: include/web_assets.h unveraendert")
    data_bereinigen()
