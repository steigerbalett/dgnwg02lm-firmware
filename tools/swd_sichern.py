#!/usr/bin/env python3
"""
Flash des Gateways per SWD sichern (ST-Link + OpenOCD), Xiaomi Gateway 2. Schreibt nichts.

    py swd_sichern.py

Fuer den Notfall: Geht beim Flashen der erste Block kaputt, in dem der Bootloader liegt, holt
"py swd_umschalten.py reparieren gateway-sicherung.bin" ihn zurueck. Die Datei enthaelt den
Flash bis zum Ende der zweiten Bank, eigene Toene sind nicht dabei. Braucht swd_basis.py und
swd_umschalten.py im selben Ordner.

gateway-sicherung.bin enthaelt WLAN-Passwort und Token: nie weitergeben.
"""
import os
import sys

from swd_basis import Stop, arguments, check_boot2, read_flash, same, save
from swd_umschalten import SLOTS, bank_size, banks, tables

NAME = "gateway-sicherung.bin"
STEP = 0x80000


def main():
    os.chdir(os.path.dirname(os.path.abspath(__file__)))
    if arguments():
        print(__doc__)
        return 2
    if os.path.exists(NAME):
        raise Stop("%s gibt es schon. Eine alte Sicherung ueberschreibt das Skript nicht." % NAME)
    head = read_flash(0, SLOTS[1] + 0x1000)      # Bootloader und die beiden Tabellen
    check_boot2(head)
    b = banks(tables(head)[2])
    size = max(start + bank_size(b[start]) for start in b)
    size += -size % STEP
    data = b""
    while len(data) < size:
        piece = read_flash(len(data), STEP)
        if not same(len(data), piece):
            raise Stop("Zweimal gelesen, zwei Ergebnisse. Bitte die Kabel pruefen.")
        data += piece
        print(">> %d von %d KB" % (len(data) // 1024, size // 1024), flush=True)
    if data[:len(head)] != head:
        raise Stop("Zweimal gelesen, zwei Ergebnisse. Bitte die Kabel pruefen.")
    save(NAME, data)
    print("\nFERTIG: nur gelesen, nichts geschrieben. %s an einem zweiten Ort" % NAME)
    print("aufheben und privat halten.")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except Stop as e:
        print("\nABBRUCH: %s" % e)
        sys.exit(1)
    except KeyboardInterrupt:
        print("\nABBRUCH durch Tastendruck. Es wurde nichts geschrieben.")
        sys.exit(1)
    finally:
        if os.path.exists("swd-tmp.cfg"):
            os.remove("swd-tmp.cfg")
