#!/usr/bin/env python3
"""
Firmware per SWD schreiben und starten (ST-Link + OpenOCD), Xiaomi Gateway 2.

    py swd_flashen.py                     die Initial-Version (dgw-initial*.bin im selben Ordner)
    py swd_flashen.py dgw.bin             eine bestimmte Datei, auch die normale Firmware

Die Initial-Version kann nur WLAN einrichten und Updates einspielen, dafuer ist sie schnell
geschrieben. Danach im Browser http://<IP des Gateways>/ oeffnen und dort die normale
Firmware einspielen.

Geht beim ersten Flashen und spaeter. Die Firmware kommt immer in Bank B. Startet das Gateway bisher aus Bank A, wird danach auf
Bank B umgeschaltet. WLAN-Daten und Einstellungen bleiben, der Zigbee-Chip wird nicht
angefasst. Braucht swd_basis.py und swd_umschalten.py im selben Ordner.

sector0-vor-flashen.bin enthaelt WLAN-Passwort und Token: nicht weitergeben.
"""
import glob
import os
import re
import struct
import sys

from swd_basis import (BANK_B, BANK_SIZES, BLOCK, B_START, Stop, arguments, check_boot2, crc32, load,
                       read_flash, save, write_blocks, write_boot_block)
from swd_umschalten import SLOTS, bank_size, banks, tables, with_bank

BACKUP = "sector0-vor-flashen.bin"


def check(fw):
    """Version der Firmware-Datei. Gleiche Pruefungen wie beim Update im Browser."""
    if len(fw) > max(BANK_SIZES) or len(fw) < 0x1000:
        raise Stop("Die Datei hat nicht die Groesse einer Firmware.")
    magic, sig, _, n, entry = struct.unpack_from("<4sIIII", fw)
    if magic != b"MRVL" or sig != 0x2E9CF17B or not 0 < n <= 9:
        raise Stop("Die Datei ist keine Marvell-Firmware.")
    xip = False
    for i in range(n):
        _, off, ln, addr, crc = struct.unpack_from("<IIIII", fw, 20 + 20 * i)
        if off < 0xC8 or off + ln > len(fw) or crc32(fw[off:off + ln]) != crc:
            raise Stop("Die Datei ist beschaedigt, bitte noch einmal herunterladen.")
        if 0x1F000000 <= addr < 0x20000000:
            if addr - 0x1F000000 != off:
                raise Stop("Die Firmware ist fuer eine andere Adresse gebaut.")
            xip |= addr <= entry < addr + ln
    m = re.search(rb"DGNWG02LM Firmware (\d+\.\d+\.\d+(?:-\w+)?(?: minimal| initial)?)", fw)
    if not xip or not m:
        raise Stop("Das ist keine eigene Firmware fuer das DGNWG02LM.")
    return m.group(1).decode()


def newest():
    def number(name):
        m = re.search(r"dgw-(?:initial|mini)-(\d+)\.(\d+)\.(\d+)\.bin$", name)
        return tuple(map(int, m.groups())) if m else ()
    files = [f for f in glob.glob("dgw-*.bin") if number(f)]
    if not files:
        if os.path.isfile("dgw-initial.bin"):
            return "dgw-initial.bin"
        raise Stop("Im selben Ordner fehlt dgw-initial.bin oder dgw-initial-<Version>.bin.")
    return max(files, key=number)


def main():
    os.chdir(os.path.dirname(os.path.abspath(__file__)))
    args = arguments()
    if len(args) > 1 or args in (["-h"], ["--help"]):
        print(__doc__)
        return 2
    name = args[0] if args else newest()
    if not os.path.isfile(name):
        raise Stop("Datei fehlt im Ordner: %s" % name)
    fw = load(name)
    want = check(fw)
    print(">> %s: Version %s, %d KB" % (name, want, len(fw) // 1024))

    head = read_flash(0, SLOTS[1] + 0x1000)      # Bootloader und die beiden Tabellen
    check_boot2(head)
    b = banks(tables(head)[2])
    active = max(b, key=lambda s: b[s][1])
    if len(fw) > bank_size(b[BANK_B]):
        raise Stop("Die Datei ist groesser als Bank B. Zuerst die Initial-Version schreiben\n"
                   "(py swd_flashen.py ohne Dateinamen), die normale Firmware dann im Browser.\n"
                   "Dabei wird die Bank groesser.")

    image = read_flash(B_START, BANK_B - B_START) + fw      # was davor liegt, bleibt
    image += b"\xff" * (-len(image) % BLOCK)
    if not write_blocks(B_START, image):
        raise Stop("Bank B ist nicht in Ordnung. Einfach noch einmal starten.\n"
                   "Klappt es wieder nicht, die Ausgabe aufheben und ein Issue anlegen.")
    if active != BANK_B:
        s0 = read_flash(0, BLOCK)
        if s0[:len(head)] != head:
            raise Stop("Zweimal gelesen, zwei Ergebnisse. Bitte die Kabel pruefen.")
        new = with_bank(s0, BANK_B)
        chk = banks(tables(new)[2])
        if max(chk, key=lambda s: chk[s][1]) != BANK_B:
            raise Stop("Interner Fehler in der neuen Tabelle. Bank A startet weiter.")
        save(BACKUP, s0)
        write_boot_block(new, BACKUP)
    print("\nFERTIG: Beim naechsten Einschalten startet %s." % want)
    print("ST-Link abziehen, 3,3-V-Netzteil kurz trennen und wieder anschliessen.")
    if want.endswith(("minimal", "initial")):
        print("Danach http://<IP des Gateways>/ oeffnen und die normale Firmware einspielen.")
        print("Kennt das Gateway dein WLAN nicht (mehr), oeffnet es nach etwa 3 Minuten das WLAN")
        print("DGNWG02LM-xxxx (Passwort gateway2setup). Beim Verbinden erscheint die Einrichtung.")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except Stop as e:
        print("\nABBRUCH: %s" % e)
        sys.exit(1)
    except KeyboardInterrupt:
        print("\nABBRUCH durch Tastendruck. Strom anlassen und einfach neu starten.")
        sys.exit(1)
    finally:
        if os.path.exists("swd-tmp.cfg"):
            os.remove("swd-tmp.cfg")
