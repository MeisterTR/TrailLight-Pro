#!/usr/bin/env python3
"""Sammelt die Build-Artefakte fuer den ESP-Web-Tools-Installer.

Wird von .github/workflows/installer.yml aufgerufen, laeuft aber auch lokal:

    pio run -e lolin32
    pio run -e lolin32 -t buildfs
    python tools/make_installer.py --repo ../TrailLight-Pro-installer

Legt im Zielrepo einen Ordner je Firmware-Version an, schreibt dessen
manifest.json und haelt versions.json sowie das Wurzel-manifest.json aktuell.

Die Partitions-Offsets werden aus der tatsaechlich verwendeten CSV gelesen,
nicht hart kodiert -- ein Wechsel des Partitionsschemas wirkt damit
automatisch, ohne dass hier etwas anzupassen waere.
"""

import argparse
import configparser
import json
import os
import re
import shutil
import sys

# Feste Offsets des ESP32-Bootvorgangs. Diese drei stehen nicht in der
# Partitionstabelle, sondern liegen davor.
BOOTLOADER_OFFSET = 0x1000   # bei ESP32; S3/C3 nutzen 0x0
PARTITIONS_OFFSET = 0x8000


def fail(msg):
    print(f"FEHLER: {msg}", file=sys.stderr)
    sys.exit(1)


def read_ini(project):
    ini = configparser.ConfigParser()
    ini.read(os.path.join(project, "platformio.ini"))
    envs = [s for s in ini.sections() if s.startswith("env:")]
    default = None
    if ini.has_option("platformio", "default_envs"):
        default = "env:" + ini.get("platformio", "default_envs").strip()
    section = default if default in envs else (envs[0] if envs else None)
    if not section:
        fail("keine [env:...] in platformio.ini gefunden")
    return ini, section


def framework_dirs():
    """Alle Framework-Pakete, deterministisch sortiert.

    PLATFORMIO_CORE_DIR ist NICHT das Paketverzeichnis -- darunter liegen
    packages/, platforms/ und penv/. Wer die Suche direkt auf den Core-Dir
    ansetzt, findet nichts, sobald PlatformIO nicht unter ~/.platformio liegt.

    Die Sortierung entscheidet bei mehreren installierten Frameworks. Ohne
    sie haengt das Ergebnis an der Reihenfolge von os.listdir.
    """
    roots = []
    pkgs = os.environ.get("PLATFORMIO_PACKAGES_DIR", "")
    if pkgs:
        roots.append(pkgs)
    core = os.environ.get("PLATFORMIO_CORE_DIR", "")
    if core:
        roots.append(os.path.join(core, "packages"))
    roots.append(os.path.expanduser("~/.platformio/packages"))

    found = []
    seen = set()
    for root in roots:
        if not root or not os.path.isdir(root):
            continue
        # Normalisieren, sonst gelten "a/packages" und "a\packages" als zwei
        # verschiedene Verzeichnisse und jedes Paket taucht doppelt auf.
        root = os.path.normcase(os.path.abspath(root))
        if root in seen:
            continue
        seen.add(root)
        for pkg in sorted(os.listdir(root)):
            if pkg.startswith("framework-arduinoespressif32"):
                found.append(os.path.join(root, pkg))
    return found


def find_partition_csv(project, ini, section):
    """Findet die Partitions-CSV: erst im Projekt, dann im Framework."""
    name = "default.csv"
    if ini.has_option(section, "board_build.partitions"):
        name = ini.get(section, "board_build.partitions").strip()

    candidates = [
        os.path.join(project, name),
        os.path.join(project, "boards", name),
    ]
    for fw in framework_dirs():
        candidates.append(os.path.join(fw, "tools", "partitions", name))

    for path in candidates:
        if path and os.path.isfile(path):
            return path
    fail(f"Partitionstabelle '{name}' nicht gefunden")


def parse_partitions(csv_path):
    """Liefert {subtype: offset} fuer app0 und die Datenpartition."""
    offsets = {}
    with open(csv_path, encoding="utf-8") as fh:
        for line in fh:
            line = line.split("#")[0].strip()
            if not line:
                continue
            cols = [c.strip() for c in line.split(",")]
            if len(cols) < 5:
                continue
            name, ptype, subtype, offset = cols[0], cols[1], cols[2], cols[3]
            if not offset:
                continue
            value = int(offset, 0)
            if ptype == "app" and subtype in ("ota_0", "factory"):
                offsets.setdefault("app", value)
            elif ptype == "data" and subtype in ("spiffs", "littlefs"):
                offsets.setdefault("fs", value)
    if "app" not in offsets:
        fail(f"keine App-Partition in {csv_path}")
    return offsets


def find_boot_app0():
    for fw in framework_dirs():
        path = os.path.join(fw, "tools", "partitions", "boot_app0.bin")
        if os.path.isfile(path):
            return path
    return None


def read_version(project):
    src = os.path.join(project, "src", "main.cpp")
    with open(src, encoding="utf-8", errors="replace") as fh:
        match = re.search(r'FW_VERSION\s*=\s*"([^"]+)"', fh.read())
    if not match:
        fail("FW_VERSION nicht in src/main.cpp gefunden")
    return match.group(1)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--repo", required=True,
                    help="Wurzel des ausgecheckten Installer-Repos")
    ap.add_argument("--project", default=os.path.dirname(
        os.path.dirname(os.path.abspath(__file__))))
    ap.add_argument("--build-dir", default=None)
    ap.add_argument("--tag", default=None,
                    help="Release-Tag, nur zur Kontrolle")
    args = ap.parse_args()

    project = os.path.abspath(args.project)
    ini, section = read_ini(project)
    env_name = section.split(":", 1)[1]
    build = args.build_dir or os.path.join(project, ".pio", "build", env_name)

    if not os.path.isdir(build):
        fail(f"Build-Verzeichnis fehlt: {build}\nVorher 'pio run' ausfuehren.")

    version = read_version(project)
    if args.tag:
        normalized = args.tag.lstrip("vV")
        if normalized != version:
            print(f"WARNUNG: Release-Tag '{args.tag}' weicht von "
                  f"FW_VERSION '{version}' ab. Es gilt FW_VERSION.")

    csv_path = find_partition_csv(project, ini, section)
    offsets = parse_partitions(csv_path)
    print(f"Partitionstabelle: {csv_path}")
    print(f"  App bei 0x{offsets['app']:X}"
          + (f", Dateisystem bei 0x{offsets['fs']:X}" if "fs" in offsets else ""))

    parts = [
        (os.path.join(build, "bootloader.bin"), BOOTLOADER_OFFSET, True),
        (os.path.join(build, "partitions.bin"), PARTITIONS_OFFSET, True),
        (find_boot_app0(), 0xE000, True),
        (os.path.join(build, "firmware.bin"), offsets["app"], True),
    ]
    if "fs" in offsets:
        # Ohne Dateisystem fehlen Logos und ggf. CSS/JS -- nur eine Warnung,
        # damit ein reiner Firmware-Build trotzdem durchlaeuft.
        parts.append((os.path.join(build, "spiffs.bin"), offsets["fs"], False))
        parts.append((os.path.join(build, "littlefs.bin"), offsets["fs"], False))

    target = os.path.join(args.repo, version)
    os.makedirs(target, exist_ok=True)

    manifest_parts = []
    seen_fs = False
    sizes = {"firmware": 0, "total": 0}
    for path, offset, required in parts:
        if not path or not os.path.isfile(path):
            if required:
                fail(f"Pflichtdatei fehlt: {path}")
            continue
        if offset == offsets.get("fs"):
            if seen_fs:
                continue          # spiffs.bin ODER littlefs.bin, nicht beide
            seen_fs = True
        shutil.copy2(path, target)
        size = os.path.getsize(path)
        sizes["total"] += size
        if os.path.basename(path) == "firmware.bin":
            sizes["firmware"] = size
        manifest_parts.append({"path": os.path.basename(path), "offset": offset})
        print(f"  + {os.path.basename(path):<16} {size:>9,} B  @ 0x{offset:X}")

    if not seen_fs and "fs" in offsets:
        print("WARNUNG: kein Dateisystem-Image gefunden "
              "('pio run -t buildfs' vergessen?)")

    manifest_parts.sort(key=lambda p: p["offset"])

    def manifest(prefix=""):
        return {
            "name": "TrailLight Pro",
            "version": version,
            "new_install_prompt_erase": True,
            "builds": [{
                "chipFamily": "ESP32",
                "parts": [{"path": prefix + p["path"], "offset": p["offset"]}
                          for p in manifest_parts],
            }],
        }

    with open(os.path.join(target, "manifest.json"), "w", encoding="utf-8") as fh:
        json.dump(manifest(), fh, indent=2)

    # Wurzel-Manifest zeigt auf die neueste Version, damit ein Aufruf ohne
    # Versionswahl immer das Aktuelle flasht.
    with open(os.path.join(args.repo, "manifest.json"), "w", encoding="utf-8") as fh:
        json.dump(manifest(prefix=f"{version}/"), fh, indent=2)

    versions = sorted(
        (d for d in os.listdir(args.repo)
         if os.path.isdir(os.path.join(args.repo, d))
         and os.path.isfile(os.path.join(args.repo, d, "manifest.json"))),
        reverse=True)

    # Dateigrößen hier festhalten: Auf GitHub Pages sind die .bin gzip-
    # komprimiert, ein HEAD-Request im Browser liefert also die komprimierte
    # Größe und damit einen zu kleinen Wert.
    index_path = os.path.join(args.repo, "versions.json")
    info = {}
    if os.path.isfile(index_path):
        try:
            with open(index_path, encoding="utf-8") as fh:
                info = json.load(fh).get("info", {})
        except (ValueError, OSError):
            info = {}
    info[version] = sizes
    info = {v: info[v] for v in versions if v in info}

    with open(index_path, "w", encoding="utf-8") as fh:
        json.dump({"latest": version, "versions": versions, "info": info},
                  fh, indent=2)

    print(f"\nVersion {version} bereitgestellt, {len(versions)} insgesamt.")


if __name__ == "__main__":
    main()
