#!/usr/bin/env python3
"""
Gemeinsamer Teil der SWD-Skripte (ST-Link + OpenOCD), Xiaomi Gateway 2. Nicht selbst starten.

Warum kein einfaches "flash write_image erase": Der Treiber mrvlqspi loescht immer ganze
64-KB-Bloecke. Im ersten Block (0x0-0xffff) liegen Bootloader, beide Partitionstabellen, die
Einstellungen (psm) und der Anfang von Bank A. Die Skripte lesen einen Block deshalb vorher aus,
aendern nur das Noetige und schreiben den ganzen Block zurueck. Alles Geschriebene wird
zurueckgelesen und verglichen.

OpenOCD holt den Flash Byte fuer Byte ueber USB, das dauert Minuten. Ein kleines Programm
im RAM des Chips (tools/schnell/lesen.c) liest deshalb selbst und bildet die Pruefsummen.
Die Skripte probieren es zuerst aus. Klappt es nicht, liest OpenOCD selbst.
"""
import hashlib
import os
import struct
import subprocess
import sys
import time
import zlib

OPENOCD = os.environ.get("OPENOCD", r"C:\openocd\bin\openocd.exe")
BLOCK = 0x10000                 # Loeschgroesse des OpenOCD-Treibers
BANK_B = 0x16A000
BANK_SIZES = 0x96000, 0x100000  # vor und nach der ersten Firmware ueber 600 KB
B_START = BANK_B & ~(BLOCK - 1)  # 0x160000

# Bootloader des Gateways, an dem alles erprobt ist
BOOT2 = (0x0, 0x4000, "0be5fd04bc99537eecbe491c5268494ed535f82c4d0f19272cd40e0f4db63160")
OTHER_BOOT2 = "--anderer-bootloader"

PREAMBLE = """\
source [find interface/stlink.cfg]
transport select hla_swd
adapter speed 400
reset_config none
set _CHIPNAME wmcore
source [find target/swj-dp.tcl]
swj_newdap $_CHIPNAME cpu -expected-id 0x2ba01477
dap create $_CHIPNAME.dap -chain-position $_CHIPNAME.cpu
target create $_CHIPNAME.cpu cortex_m -endian little -dap $_CHIPNAME.dap
$_CHIPNAME.cpu configure -work-area-phys 0x2001C000 -work-area-size 0x4000 -work-area-backup 0
flash bank mw300.flash mrvlqspi 0x0 0 0 0 $_CHIPNAME.cpu 0x46010000
init
reset halt
flash probe 0
"""


# tools/schnell/lesen.c, erzeugt mit tools/schnell/bauen.sh. Es kann nur lesen.
LESEN = bytes.fromhex("""
72b60248854600f003b8000000c00120314b324932484c685a6842f4007280b55a605a6812f40072
3dd00138f9d10223cb6000befde72a483568ed0603d50138fad10423f4e7f0688d68c0b225b103f1
005505f5843528704240082012f0010518bf3d46013885ea5202f7d101339c42e1d11948036823f0
01030360184b0468a40703d4013bfad10523d1e70a610123cee74368104e134f23f4204343f40043
43600023e3e73120d8611c620868586103201861586820f4e0505860186840f001001860064b0448
0568ae07e1d4013bfad10323ace700bf000001460004012080841e002083b8ed
""")
CODE, JOB, BUF = 0x20010000, 0x20010400, 0x20010800
PIECE = 0xA000                  # so viel passt auf einmal in den Puffer
TMP = "swd-tmp-read.bin"
_fast = None                    # None = noch nicht ausprobiert


class Stop(Exception):
    pass


def sha(b):
    return hashlib.sha256(b).hexdigest()


def load(name):
    with open(name, "rb") as f:
        return f.read()


def save(name, data):
    with open(name, "wb") as f:
        f.write(data)
        f.flush()
        os.fsync(f.fileno())


def openocd(commands):
    save("swd-tmp.cfg", (PREAMBLE + "\n".join(commands) + "\nshutdown\n").encode("ascii"))
    try:
        return subprocess.call([OPENOCD, "-f", "swd-tmp.cfg"]) == 0
    except OSError as e:
        raise Stop("OpenOCD startet nicht (%s): %s" % (OPENOCD, e))


def crc32(data):
    """wie im Chip: Startwert und Abschluss 0"""
    return zlib.crc32(data, 0xFFFFFFFF) ^ 0xFFFFFFFF


def take(name, length):
    """Inhalt der Datei, die OpenOCD geschrieben hat, und weg damit"""
    data = b""
    if os.path.exists(name):
        data = load(name)
        os.remove(name)
    return data if len(data) == length else None


def fast_run(pieces, keep, more=()):
    """Der Chip liest die Bereiche selbst. Liste mit Daten (keep) oder Pruefsummen,
    None wenn etwas nicht geklappt hat."""
    cmds = ["load_image swd-tmp-code.bin 0x%x bin" % CODE]
    for i, (offset, length) in enumerate(pieces):
        cmds += ["mww 0x%x 0x%x" % (JOB + 4 * k, v) for k, v in enumerate((offset, length, int(keep), 0))]
        cmds += ["resume 0x%x" % CODE, "wait_halt 30000",
                 "dump_image swd-tmp-job%d.bin 0x%x 0x14" % (i, JOB)]
        if keep:
            cmds.append("dump_image swd-tmp-buf%d.bin 0x%x 0x%x" % (i, BUF, length))
    save("swd-tmp-code.bin", LESEN)
    try:
        ok = openocd(cmds + list(more))
    finally:
        os.remove("swd-tmp-code.bin")
    out = []
    for i, (offset, length) in enumerate(pieces):
        job = take("swd-tmp-job%d.bin" % i, 0x14)
        data = take("swd-tmp-buf%d.bin" % i, length) if keep else None
        if not ok or job is None or (keep and data is None):
            ok = False
            continue
        o, n, _, state, crc = struct.unpack("<5I", job)
        if (o, n, state) != (offset, length, 1) or (keep and crc32(data) != crc):
            ok = False
            continue
        out.append(data if keep else crc)
    return out if ok else None


def fast_ok():
    """Einmal je Aufruf: liest der Chip dasselbe wie OpenOCD?"""
    global _fast
    if _fast is None:
        print("\n>> Probiere das schnelle Lesen aus ...", flush=True)
        spots = [(0, 64), (0xFC0, 64)]
        names = ["swd-tmp-spot%d.bin" % i for i in range(len(spots))]
        got = fast_run([(0, 0x1000)], True, ["flash read_bank 0 %s 0x%x 0x%x" % ((n,) + s)
                                              for n, s in zip(names, spots)])
        slow = [take(n, s[1]) for n, s in zip(names, spots)]
        _fast = bool(got) and all(b is not None and got[0][o:o + n] == b
                                  for b, (o, n) in zip(slow, spots))
        print(">> Klappt." if _fast else
              ">> Klappt hier nicht. Es geht wie frueher weiter, das Lesen dauert dann einige Minuten.")
    return _fast


def split(offset, length, size):
    return [(o, min(size, offset + length - o)) for o in range(offset, offset + length, size)]


def read_flash(offset, length):
    global _fast
    if fast_ok():
        print("\n>> Lese 0x%x, %d KB ..." % (offset, -(-length // 1024)), flush=True)
        got = fast_run(split(offset, length, PIECE), True)
        if got:
            return b"".join(got)
        _fast = False
        print(">> Schnelles Lesen fehlgeschlagen, noch einmal langsam.")
    take(TMP, 0)
    print("\n>> Lese 0x%x, %d KB (kann einige Minuten dauern) ..." % (offset, -(-length // 1024)), flush=True)
    ok = openocd(["flash read_bank 0 %s 0x%x 0x%x" % (TMP, offset, length)])
    data = take(TMP, length)
    if not ok or data is None:
        raise Stop("Lesen fehlgeschlagen.")
    return data


def same(offset, data):
    """Steht das im Flash? Schnell mit Pruefsummen, sonst ganz zuruecklesen."""
    if fast_ok():
        print("\n>> Pruefe 0x%x, %d KB ..." % (offset, len(data) // 1024), flush=True)
        pieces = split(offset, len(data), BLOCK)
        got = fast_run(pieces, False)
        if got:
            return got == [crc32(data[o - offset:o - offset + n]) for o, n in pieces]
    return read_flash(offset, len(data)) == data


def write_blocks(offset, data, tries=3):
    """Schreibt ganze 64-KB-Bloecke und prueft sie."""
    if offset % BLOCK or len(data) % BLOCK or not data:
        raise Stop("Interner Fehler: Bereich nicht auf 64 KB ausgerichtet.")
    name = "swd-tmp-write.bin"
    # leeres Ende weglassen, aber jeder Block muss vorkommen, sonst wird er nicht geloescht
    end = max(-(-len(data.rstrip(b"\xff")) // 256) * 256, len(data) - BLOCK + 256)
    try:
        for n in range(1, tries + 1):
            save(name, data[:end])
            print("\n>> Schreibe 0x%x, %d KB (Versuch %d von %d) ..." %
                  (offset, -(-end // 1024), n, tries), flush=True)
            if openocd(["flash write_image erase %s 0x%x bin" % (name, offset)]):
                try:
                    if same(offset, data):
                        print(">> Geschrieben und geprueft: OK")
                        return True
                except Stop as e:
                    print(e)
            print(">> Noch nicht in Ordnung.")
            time.sleep(1)
        return False
    finally:
        if os.path.exists(name):
            os.remove(name)


def write_boot_block(data, backup):
    """Der erste Block mit dem Bootloader. Wer hier abbricht, darf den Strom nicht trennen."""
    print("\n!! Jetzt wird der Block mit dem Bootloader geschrieben.")
    print("!! Strom und ST-Link NICHT trennen und nicht abbrechen, bis FERTIG erscheint.")
    try:
        ok = write_blocks(0, data)
    except KeyboardInterrupt:
        ok = False
    if not ok:
        raise Stop("Block 0 ist nicht in Ordnung. Strom ANLASSEN, nichts trennen, dann:\n"
                   "py swd_umschalten.py reparieren %s" % backup)


def part(data, region):
    return sha(data[region[0]:region[1]]) == region[2]


def check_boot2(data):
    """Ein anderer Bootloader heisst: anderes Geraet, oder es wurde falsch gelesen."""
    if part(data, BOOT2):
        return
    first = data[:BOOT2[1]]
    if OTHER_BOOT2 in sys.argv and len(set(first)) > 16:
        print(">> Unbekannter Bootloader, weiter auf eigene Gefahr.")
        return
    raise Stop("Dieser Bootloader ist unbekannt. Es wurde nichts geschrieben.\n"
               "Zuerst mit swd_sichern.py eine Sicherung machen. Passt die Verkabelung und ist es\n"
               "wirklich ein DGNWG02LM, geht es mit %s am Ende des Befehls weiter." % OTHER_BOOT2)


def arguments():
    return [a for a in sys.argv[1:] if a != OTHER_BOOT2]
