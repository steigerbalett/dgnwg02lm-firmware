#!/usr/bin/env python3
"""Stellt die Dateien eines Releases zusammen, nach make, make INITIAL=1 und zigbee/bauen.py.

Aufruf: paket.py <Ordner>
<Ordner>/dateien = zum Hochladen, <Ordner>/text.md = die Abschnitte aus CHANGELOG.md und CHANGELOG.en.md"""
import glob, hashlib, os, re, shutil, sys, zipfile

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../..")
OUT = os.path.join(ROOT, "mw320/out")
ROUTER = "LumiRouter-DGNWG02LM.bin"     # unter diesem Namen suchen die Gateways sie, ZB_FILE in app/src/dgw.h


def read(name):
    with open(os.path.join(ROOT, name), encoding="utf-8") as f:
        return f.read()


def notes(name, version):
    m = re.search(rf"^## {re.escape(version)}\b[^\n]*\n(.*?)(?=^## |\Z)", read(name), re.M | re.S)
    return m[1].strip() if m else ""


def main(target):
    version = re.search(r"^VERSION \?= (\S+)$", read("mw320/Makefile"), re.M)[1]
    german, english = notes("CHANGELOG.md", version), notes("CHANGELOG.en.md", version)
    if not german:
        sys.exit(f"In CHANGELOG.md fehlt der Abschnitt ## {version}")
    files = os.path.join(target, "dateien")
    os.makedirs(files, exist_ok=True)
    if os.listdir(files):
        sys.exit(f"{files} ist nicht leer")
    for name in ("dgw", "dgw-initial"):
        with open(f"{OUT}/{name}/{name}.bin", "rb") as f:
            if f"DGNWG02LM Firmware {version}".encode() not in f.read():
                sys.exit(f"{name}.bin ist nicht Version {version}")
        shutil.copyfile(f"{OUT}/{name}/{name}.bin", f"{files}/{name}-{version}.bin")
    shutil.copyfile(f"{OUT}/dgw/LIZENZ.txt", f"{files}/LIZENZ.txt")      # nennt auch alles aus dgw-initial
    router = re.search(r'JN_NEWEST "([^"]+)"', read("app/src/dgw.h"))[1]
    with open(f"{OUT}/zigbee/{ROUTER}", "rb") as f:
        if f"Version: {router}\0".encode() not in f.read():
            sys.exit(f"{ROUTER} ist nicht Version {router}")
    shutil.copyfile(f"{OUT}/zigbee/{ROUTER}", f"{files}/{ROUTER}")
    with open(f"{files}/LIZENZ-ZIGBEE.txt", "w", encoding="utf-8", newline="\n") as f:
        f.write(read("zigbee/LIZENZ-BIN.txt") + "\n\n" + read("LICENSE"))
    inside = [(p, os.path.basename(p)) for p in sorted(glob.glob(os.path.join(ROOT, "tools/swd_*.py")))]
    inside += [(f"{files}/dgw-initial-{version}.bin", f"dgw-initial-{version}.bin"), (f"{OUT}/dgw-initial/LIZENZ.txt", "LIZENZ.txt")]
    inside += [(os.path.join(ROOT, n), n) for n in ("LICENSE", "NOTICE")]      # fuer die Skripte
    with zipfile.ZipFile(f"{files}/swd-werkzeuge.zip", "w", zipfile.ZIP_DEFLATED) as z:
        for path, name in inside:
            i = zipfile.ZipInfo(name, (2026, 1, 1, 0, 0, 0))
            i.compress_type, i.external_attr = zipfile.ZIP_DEFLATED, 0o644 << 16
            with open(path, "rb") as f:
                z.writestr(i, f.read())
    sums = "".join(f"{hashlib.sha256(open(p, 'rb').read()).hexdigest()}  {os.path.basename(p)}\n" for p in sorted(glob.glob(files + "/*")))
    with open(f"{files}/SHA256SUMS.txt", "w", encoding="utf-8", newline="\n") as f:
        f.write(sums)
    small = os.path.getsize(f"{files}/dgw-{version}.bin") <= 0x96000
    way = ("Das geht direkt, die Einstellungen bleiben." if small else
           f"Läuft auf dem Gateway noch eine ältere Fassung als 0.8.1, zuerst `dgw-initial-{version}.bin` einspielen: Sie macht den Platz dafür.")
    way_en = ("This works directly, the settings are kept." if small else
              f"If the gateway still runs a version older than 0.8.1, install `dgw-initial-{version}.bin` first: it makes room for it.")
    text = f"""{german}

### Welche Datei?

- **`dgw-{version}.bin`**: die Firmware. Im Browser unter System, Firmware-Update einspielen. {way}
- **`{ROUTER}`**: die Router-Firmware {router} für den Zigbee-Chip. Im Browser unter Zigbee, Zigbee-Chip flashen.
- **`dgw-initial-{version}.bin`**: die Initial-Version zum ersten Flashen per SWD. Sie richtet nur das WLAN ein und nimmt Updates an.
- **`swd-werkzeuge.zip`**: Skripte für das erste Flashen, mit der Initial-Version.

Die Firmware enthält Teile von Marvell, die Router-Firmware Teile von NXP. Bitte nur zusammen mit `LIZENZ.txt` und `LIZENZ-ZIGBEE.txt` weitergeben, darin steht auch die Quelle.
"""
    if english:
        text += f"""
---

## English

{english}

### Which file?

- **`dgw-{version}.bin`**: the firmware. Install it in the browser under System, Firmware update. {way_en}
- **`{ROUTER}`**: the router firmware {router} for the Zigbee chip. Install it in the browser under Zigbee, Flash the Zigbee chip.
- **`dgw-initial-{version}.bin`**: the initial version for the first flashing over SWD. It only sets up the Wi-Fi and accepts updates.
- **`swd-werkzeuge.zip`**: scripts for the first flashing, with the initial version.

The firmware contains parts by Marvell, the router firmware parts by NXP. Please pass them on only together with `LIZENZ.txt` and `LIZENZ-ZIGBEE.txt`, they also name the source.
"""
    with open(os.path.join(target, "text.md"), "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    print(sums, end="")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(sys.argv[1])
