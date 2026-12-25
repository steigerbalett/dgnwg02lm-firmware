#!/usr/bin/env python3
"""Baut die Router-Firmware des Zigbee-Chips: Lumi Router in der Fassung aus mw320/fremd.json plus die Patches hier.

Aufruf: bauen.py [Ordner]     ohne Ordner: Lumi-Router-JN5169 neben dem Repo (Linux oder WSL, git, make und curl)

Ergebnis: mw320/out/zigbee/LumiRouter-DGNWG02LM.bin, Byte fuer Byte immer gleich. Die Pruefsumme in SHA256SUMS
schuetzt auch davor, dass sich beim Herunterladen etwas eingeschlichen hat. Nach einer gewollten Aenderung gehoert
die neue dort hinein, und die neue Version nach JN_NEWEST in app/src/dgw.h."""
import glob, hashlib, os, re, shutil, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "../mw320/tools"))
import holen     # noqa: E402

NAME = "LumiRouter-DGNWG02LM.bin"
OUT = os.path.join(HERE, "../mw320/out/zigbee", NAME)
DATE = "20261225"       # steht in der Firmware, mit dem Datum von heute waere jeden Tag eine andere Datei richtig


def read(path):
    with open(path, encoding="utf-8") as f:
        return f.read()


def newest():
    return re.search(r'JN_NEWEST "([^"]+)"', read(os.path.join(HERE, "../app/src/dgw.h")))[1]


def check():
    """"" oder was an der fertigen Datei nicht stimmt"""
    with open(OUT, "rb") as f:
        d = f.read()
    if f"Version: {newest()}\0".encode() not in d:
        return f"ist nicht Version {newest()} (JN_NEWEST in app/src/dgw.h)"
    s = hashlib.sha256(d).hexdigest()
    return "" if s == read(os.path.join(HERE, "SHA256SUMS")).split()[0] else f"hat eine andere Pruefsumme als in zigbee/SHA256SUMS: {s}"


def main(folder):
    if os.path.isfile(OUT) and not check():
        return print(f"{NAME}: Version {newest()}, schon da")
    holen.fetch(folder, "Lumi-Router-JN5169")
    holen.git(folder, "checkout", "-qf", "HEAD")
    holen.git(folder, "clean", "-qfd")
    holen.git(folder, "apply", "--whitespace=nowarn", *sorted(glob.glob(os.path.join(HERE, "*.patch"))))
    holen.git(folder, "submodule", "update", "-q", "--init", "--depth", "1")
    for a in (["install-toolchain"], ["clean"], ["BOARD=DGNWG02LM", f"BUILD_DATE={DATE}"]):
        subprocess.run(["make", "-C", folder, *a], check=True, stdout=subprocess.DEVNULL)
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    shutil.copyfile(os.path.join(folder, "build", f"LumiRouter-DGNWG02LM_{DATE}.bin"), OUT)
    if check():
        sys.exit(f"{NAME} {check()}")
    print(f"{NAME}: Version {newest()}")


if __name__ == "__main__":
    main(os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, "../../Lumi-Router-JN5169")))
