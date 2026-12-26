#!/usr/bin/env python3
"""Baut den Release-Text aus FW_VERSION und der Commit-Historie.

Wird von .github/workflows/release.yml aufgerufen, laeuft aber genauso von
Hand -- so laesst sich der Text ansehen, bevor irgendetwas veroeffentlicht
wird:

    python tools/release_notes.py                 # nach stdout
    python tools/release_notes.py -o notes.md     # in eine Datei

Warum ein eigenes Skript und keine zwanzig Zeilen im Workflow: Der Text
haengt an Dingen, die man pruefen koennen muss -- welcher Tag der Vorgaenger
ist, ob die Partitionstabelle gewechselt hat, ob das Dateisystem neu
geflasht werden muss. Das im YAML zu debuggen heisst, jeden Versuch durch
GitHub Actions zu schicken.
"""

import argparse
import os
import re
import subprocess
import sys

REPO_URL = "https://github.com/MeisterTR/TrailLight-Pro"


def fail(msg):
    print("FEHLER: " + msg, file=sys.stderr)
    sys.exit(1)


def git(*args, cwd=None):
    """git aufrufen und stdout zurueckgeben; leer bei Fehler."""
    try:
        out = subprocess.run(["git"] + list(args), cwd=cwd,
                             capture_output=True, check=True)
        return out.stdout.decode("utf-8", "replace").strip()
    except (subprocess.CalledProcessError, FileNotFoundError):
        return ""


def read_version(project):
    src = os.path.join(project, "src", "main.cpp")
    with open(src, encoding="utf-8", errors="replace") as fh:
        m = re.search(r'FW_VERSION\s*=\s*"([^"]+)"', fh.read())
    if not m:
        fail("FW_VERSION nicht in src/main.cpp gefunden")
    return m.group(1)


def previous_tag(project, version):
    """Der zuletzt vergebene Tag, der NICHT der aktuelle ist.

    Sortiert wird ueber das Schema selbst (JJJJ.MM.NNNN ist lexikografisch
    zugleich chronologisch), nicht ueber das Tag-Datum -- ein nachtraeglich
    gesetzter Tag wuerde sonst die Reihenfolge durcheinanderbringen.
    """
    tags = [t for t in git("tag", "--list", cwd=project).splitlines() if t.strip()]
    tags = sorted(t.strip() for t in tags if t.strip() != version)
    return tags[-1] if tags else ""


def commits_since(project, seit):
    """Liste von (subject, body) seit `seit`; ohne `seit` die letzten 20."""
    bereich = (seit + "..HEAD") if seit else "-20"
    # \x1e trennt Commits, \x1f Betreff von Rumpf -- beides kommt in
    # Commit-Texten nicht vor, anders als jedes druckbare Trennzeichen.
    roh = git("log", bereich, "--no-merges", "--format=%s\x1f%b\x1e", cwd=project)
    eintraege = []
    for teil in roh.split("\x1e"):
        teil = teil.strip()
        if not teil:
            continue
        betreff, _, rumpf = teil.partition("\x1f")
        eintraege.append((betreff.strip(), rumpf.strip()))
    return eintraege


def datei_geaendert(project, seit, muster):
    """Hat sich seit `seit` eine Datei geaendert, auf die `muster` passt?"""
    if not seit:
        return False
    namen = git("diff", "--name-only", seit + "..HEAD", cwd=project).splitlines()
    return any(re.search(muster, n) for n in namen)


def partitionstabelle_gewechselt(project, seit):
    """Ein Wechsel der Tabelle laesst sich NICHT ueber OTA einspielen."""
    if not seit:
        return False
    diff = git("diff", seit + "..HEAD", "--", "platformio.ini", cwd=project)
    return any(z.startswith(("+", "-")) and "board_build.partitions" in z
               for z in diff.splitlines())


def groessen(build_dir):
    dateien = ["firmware.bin", "spiffs.bin"]
    out = []
    for name in dateien:
        pfad = os.path.join(build_dir, name)
        if os.path.isfile(pfad):
            out.append((name, os.path.getsize(pfad)))
    return out


def de(n):
    return format(n, ",").replace(",", ".")


def baue_text(project, build_dir, headline):
    version = read_version(project)
    vorher = previous_tag(project, version)
    eintraege = commits_since(project, vorher)

    z = []
    z.append("# TrailLight Pro " + version)
    z.append("")
    if headline:
        z.append(headline.strip())
        z.append("")

    # --- Was beim Einspielen zu beachten ist -----------------------------
    z.append("## Update einspielen")
    z.append("")
    if partitionstabelle_gewechselt(project, vorher):
        z.append("> **Diese Version braucht einmalig ein Kabel.** Die "
                 "Partitionstabelle hat sich geändert, und ein Wechsel "
                 "der Tabelle lässt sich nicht über OTA einspielen "
                 "— das neue Abbild landet immer in einer Partition, "
                 "die es so noch nicht gibt.")
        z.append(">")
        z.append("> ```bash")
        z.append("> pio run -t upload")
        z.append("> pio run -t uploadfs")
        z.append("> ```")
        z.append(">")
        z.append("> Der NVS-Bereich bleibt unberührt: WLAN-Zugang, "
                 "BLE-Kopplung und Tastenbelegung überleben.")
    else:
        z.append("Über die Weboberfläche: **⚙️ → Reiter "
                 "*Update* → Firmware-Datei wählen → "
                 "Aktualisierung starten.** Die `firmware.bin` hängt "
                 "unten an diesem Release.")
        z.append("")
        z.append("Die Konfiguration bleibt erhalten — WLAN-Zugang, "
                 "BLE-Kopplung und Tastenbelegung liegen im NVS, den OTA "
                 "nicht anfasst. Schlägt die Übertragung fehl, "
                 "läuft die alte Firmware unverändert weiter.")
        if datei_geaendert(project, vorher, r"^data/"):
            z.append("")
            z.append("> **Zusätzlich `pio run -t uploadfs`:** Im "
                     "Dateisystem hat sich etwas geändert. Ohne diesen "
                     "Schritt fehlt das Logo; die Oberfläche "
                     "funktioniert trotzdem.")
    z.append("")

    # --- Aenderungen -----------------------------------------------------
    if vorher:
        z.append("## Änderungen seit " + vorher)
    else:
        z.append("## Änderungen")
    z.append("")
    if not eintraege:
        z.append("_Keine Commits seit dem letzten Tag._")
    for betreff, rumpf in eintraege:
        z.append("### " + betreff)
        z.append("")
        if rumpf:
            # Die Mitarbeit-Zeilen gehoeren in die Historie, nicht in den
            # Release-Text.
            zeilen = [r for r in rumpf.splitlines()
                      if not r.lower().startswith(("co-authored-by:",
                                                   "signed-off-by:"))]
            while zeilen and not zeilen[-1].strip():
                zeilen.pop()
            z.extend(zeilen)
            z.append("")
    z.append("")

    # --- Dateien ---------------------------------------------------------
    g = groessen(build_dir) if build_dir else []
    if g:
        z.append("## Dateien")
        z.append("")
        z.append("| Datei | Größe |")
        z.append("|---|---:|")
        for name, size in g:
            z.append("| `%s` | %s B |" % (name, de(size)))
        z.append("")

    z.append("---")
    z.append("")
    z.append("Direkt flashen ohne Download: <https://tlp.i-rensen.de/>")
    if vorher:
        z.append("")
        z.append("Vollständiger Vergleich: %s/compare/%s...%s"
                 % (REPO_URL, vorher, version))
    return "\n".join(z) + "\n"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--project", default=os.path.dirname(
        os.path.dirname(os.path.abspath(__file__))))
    ap.add_argument("--build-dir", default=None,
                    help="fuer die Dateigroessen; Standard .pio/build/lolin32")
    ap.add_argument("--headline", default="",
                    help="ein Satz ganz oben, optional")
    ap.add_argument("-o", "--out", default=None)
    args = ap.parse_args()

    project = os.path.abspath(args.project)
    build = args.build_dir or os.path.join(project, ".pio", "build", "lolin32")
    text = baue_text(project, build if os.path.isdir(build) else None,
                     args.headline)

    if args.out:
        with open(args.out, "w", encoding="utf-8", newline="\n") as fh:
            fh.write(text)
        print("Release-Text geschrieben nach " + args.out, file=sys.stderr)
    else:
        sys.stdout.write(text)


if __name__ == "__main__":
    main()
