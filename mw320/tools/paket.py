#!/usr/bin/env python3
"""Stellt die Dateien eines Releases zusammen, nach make und make INITIAL=1.

Aufruf: paket.py <Ordner>
<Ordner>/dateien = zum Hochladen, <Ordner>/text.md = der Abschnitt aus CHANGELOG.md"""
import glob, hashlib, os, re, shutil, sys, zipfile

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../..")
OUT = os.path.join(ROOT, "mw320/out")


def read(name):
    with open(os.path.join(ROOT, name), encoding="utf-8") as f:
        return f.read()


def main(target):
    version = re.search(r"^VERSION \?= (\S+)$", read("mw320/Makefile"), re.M)[1]
    notes = re.search(rf"^## {re.escape(version)}\b[^\n]*\n(.*?)(?=^## |\Z)", read("CHANGELOG.md"), re.M | re.S)
    if not notes or not notes[1].strip():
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
    way = ("Das geht direkt, die Einstellungen bleiben." if os.path.getsize(f"{files}/dgw-{version}.bin") <= 0x96000 else
           f"Läuft auf dem Gateway noch eine ältere Fassung als 0.8.1, zuerst `dgw-initial-{version}.bin` einspielen: Sie macht den Platz dafür.")
    with open(os.path.join(target, "text.md"), "w", encoding="utf-8", newline="\n") as f:
        f.write(f"""{notes[1].strip()}

### Welche Datei?

- **`dgw-{version}.bin`**: die Firmware. Im Browser unter System, Firmware-Update einspielen. {way}
- **`dgw-initial-{version}.bin`**: die Initial-Version zum ersten Flashen per SWD. Sie richtet nur das WLAN ein und nimmt Updates an.
- **`swd-werkzeuge.zip`**: Skripte für das erste Flashen, mit der Initial-Version.

Die Firmware enthält Teile von Marvell. Bitte nur zusammen mit `LIZENZ.txt` weitergeben, darin steht auch die Quelle.
""")
    print(sums, end="")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(sys.argv[1])
