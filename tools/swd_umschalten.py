#!/usr/bin/env python3
"""
Per SWD auf die Firmware in der anderen Bank zurueckschalten (ST-Link + OpenOCD).
Fuer den Fall, dass nach einem Update die Weboberflaeche nicht mehr erreichbar ist.

    py swd_umschalten.py status           nur lesen: welche Version liegt wo, was startet
    py swd_umschalten.py umschalten 0.8.1 die andere Bank starten, wenn dort 0.8.1 liegt
    py swd_umschalten.py reparieren <Datei>
                                          ersten Block aus sector0-vor-flashen.bin,
                                          sector0-vor-umschalten.bin oder gateway-sicherung.bin
                                          wiederherstellen, nur wenn das Schreiben gerade
                                          schiefgegangen ist

Beim Umschalten wird keine Firmware geschrieben, nur die aeltere der beiden Partitionstabellen.
Bootloader, Einstellungen und beide Firmwares bleiben, wie sie sind. Weil OpenOCD nur
ganze 64-KB-Bloecke loescht, wird der erste Block dafuer gelesen und mit der neuen
Tabelle zurueckgeschrieben. Braucht swd_basis.py im selben Ordner.

Bekannte Versionen erkennt das Skript am Kopf, in dem die Pruefsummen aller Teile stehen,
und am Ende. Nur eine unbekannte Firmware wird ganz gelesen und nachgerechnet.

sector0-vor-umschalten.bin enthaelt WLAN-Passwort und Token: nicht weitergeben.
"""
import hashlib
import os
import re
import struct
import sys

from swd_basis import (BANK_SIZES, BLOCK, Stop, arguments, check_boot2, crc32, load, read_flash, save, write_blocks,
                       write_boot_block)

BACKUP = "sector0-vor-umschalten.bin"
SLOTS = (0x4000, 0x5000)
BANKS = {0xA000: "A", 0x16A000: "B"}
HEAD = 0xC8
TAIL = 0x100
# Fertige Fassungen des Autors. Selbst gebaute Firmware wird ganz gelesen und nachgerechnet.
KNOWN = {     # SHA-256 der ersten 200 und der letzten 256 Bytes: Version, Laenge
    "c332be58be1e0971c9d1c1bffeeb127ecaebf5aaf1c0123ab6cf9d16bf969370": ("0.8.1", 0x88b08),
    "2656ab17fc432c18003f56823504d13f17a7a63c732f145b134d90cb458d0a2e": ("0.8.1 initial", 0x609f0),
    "af057584545e8bed88ec55389fc01b7b291354c6b16d881e57d0eaf94a129655": ("0.8.2", 0x88a48),
    "4d776948dd9a6effd8c7681c48bdb5c7a2a3295e35c9d11a82248f9bfdf0426f": ("0.8.2 initial", 0x60a70),
    "b969aaabaf4816902caf478db15a1266a4f1d9f01f945c651e5251729b5a6c10": ("0.8.3", 0x88a48),
    "a0f72a29f00ec4028d7b58a3bfa206ffdc52ca4dc0f601ba095995522567d6f2": ("0.8.3 initial", 0x60a70),
    "af205555032e331c4cc50072d39b0b05751a5f8d55aef62c06f3b0bbc718358d": ("0.9.0", 0x89738),
    "898458d50bcab8db22c223bd04ca3f4cdffce479faea87762433c9f806df02b8": ("0.9.0 initial", 0x60b90),
    "e0164930c5ef6082305f0eb0654b82392e2d5c728de4757117f8bbfb0bd12847": ("0.9.1", 0x8c878),
    "f40cd553b862dcf40bbd8acf0d6477b8b09bfdcfdcd78e008ce413bfa5d605ad": ("0.9.1 initial", 0x60d60),
    "f50555173f37fbfb8ebd372ee8a118c2fbb8ef1ad83becdc8eea9d50d240a59c": ("0.9.2", 0x87c38),
    "dd1ed8489e400ef7e0468c17c8778d8fddf861b428a39e8660727090567aa553": ("0.9.2 initial", 0x632c0),
    "99a5d60b296a9cb7db83859ecf3f1ec23bd2385c2b608046d38e439265724f7f": ("0.9.3", 0x89738),
    "0be6f0eb9c59201abdddf35c2bf0436ee510d9049daff75959776d4f51875613": ("0.9.3 initial", 0x632c0),
    "f38e801f2a0222e8958299115266ebe21469deb9ec69ab745e0f30e4940d7a6b": ("0.9.4", 0x8d708),
    "e3d6e2ab776733d8f179d03b8bcc410e90cf0e5ea2301911eb28996a238af2ac": ("0.9.4 initial", 0x632c0),
    "8b6cfa937c7daf0fa3821a9bdfb15a4540427820a68a64c10c2eabd6ba6a633e": ("0.9.5", 0x8dac8),
    "6b80d7468c4e2c7db941cca4a1a53ad0542bc016860c3a83a5593563b1f28ac5": ("0.9.5 initial", 0x632c0),
    "d6f0d76dba06e86cebd4842c9e473f67b0a46706280b85bb7cd8b3e74eccf5c1": ("0.9.6", 0x8e468),
    "8f482fbf8132a2e819a558c05d7a3578ad2c6c1b06a6a346a379de87e48f6a6b": ("0.9.6 initial", 0x63310),
    "fda626dfe57bf81562f216e8e4b1cecfd1649b95b701291469ec31d1f919f21e": ("0.9.7", 0x8e13c),
    "6b99af000c354ffaa7d1ef7ac660cf4ce359f1754aa09c2f37cd6a6bb9a2c7de": ("0.9.7 initial", 0x63300),
    "8d829a59548db3034ee898cf179636b68072b920ea45d4b4ee9d816d5675e20d": ("0.9.8", 0x8e1bc),
    "4bdbe7354ee73c1218f69f5ef87e80054ad8750d69005be92c527bf3a5eff879": ("0.9.8 initial", 0x63300),
    "f895845e0b1ebed95102f9a27ce1e10abf786f62ada2d019cb7191cb305f48c3": ("0.9.9", 0x8e83c),
    "d4b8133cf969e1040259e4eb060820f11d7876cf31a8579c779848ecb8795aba": ("0.9.9 initial", 0x63300),
    "9e81808dc16c7162279d28ef60c0307df1ab47ff3a68cc4a48af7c29c2bb41af": ("0.9.10", 0x8e94c),
    "79eb17006d0e7a1998d0012f4c089418f5869bf178601059327f05fa38eee6a4": ("0.9.10 initial", 0x63400),
    "c6b35f5d7f8061945501ba1f2702d6e3fc20caed2afd007f939cbdf904331159": ("0.9.11", 0x8e9ac),
    "185d22a4bbfcc2411e339ffee2d3f6c3de18a4ffd0d30ce05d1af26fd5b1cd80": ("0.9.11 initial", 0x63400),
    "0887d76d0cc7d97f255f895de4b9bdfd61c3e2cf17dd07fc64a4513ca1f8daef": ("0.9.12", 0x8ed2c),
    "3cb654d5ddc99a2c6d1d45783ac470f69b723dec5d8988dbe29bc002e33eb9e0": ("0.9.12 initial", 0x63400),
    "ddd5cc006b857ac0a3d10981ea9b3d4b7af7a6ac21705b9dbafc2a75a1919cb3": ("0.9.13", 0x8ed2c),
    "c8865d1bad538d8677269b4adbb69aa8b4ee6587756a0c354015a7db8a7e6dbb": ("0.9.13 initial", 0x63400),
    "1b37e27b4c97edb1555e021063d919bfba5a98aec7b81b7a390d26be1f362593": ("0.9.14", 0x8eddc),
    "f3455ac4cfd662d901fbeba30289ac8e646aeebacc1a5934b49db3e1456d395d": ("0.9.14 initial", 0x63400),
}


def parse(sec):
    """(Nummer der Tabelle, Eintraege), None wenn die Tabelle nicht gueltig ist"""
    magic, ver, n, gen, hcrc = struct.unpack_from("<4sHHII", sec)
    if magic != b"WMPT" or ver != 1 or not 0 < n <= 64 or crc32(sec[:12]) != hcrc:
        return None
    body = sec[16:16 + 24 * n]
    if crc32(body) != struct.unpack_from("<I", sec, 16 + 24 * n)[0]:
        return None
    return gen, [bytearray(body[i:i + 24]) for i in range(0, 24 * n, 24)]


def banks(entries):
    """Adresse der Bank -> (Eintrag, Nummer), die hoechste Nummer startet"""
    r = {}
    for e in entries:
        if bytes(e[2:10]).rstrip(b"\0") == b"appfw":
            start, size, gen = struct.unpack_from("<III", e, 12)
            if start not in BANKS or size not in BANK_SIZES:
                raise Stop("Unbekannte Aufteilung des Speichers. Es wurde nichts geschrieben.")
            r[start] = (e, gen)
    if len(r) != 2 or len({g for _, g in r.values()}) != 2:
        raise Stop("Die beiden Banken sind nicht eindeutig. Es wurde nichts geschrieben.")
    return r


def tables(s0):
    """(Platz der gueltigen Tabelle, Nummer, Eintraege)"""
    t = [(p[0], slot, p[1]) for slot in SLOTS for p in [parse(s0[slot:slot + 0x1000])] if p]
    if not t:
        raise Stop("Keine gueltige Partitionstabelle gefunden. Es wurde nichts geschrieben.")
    gen, slot, entries = max(t, key=lambda x: x[0])
    return slot, gen, entries


def with_bank(s0, start):
    """Block 0 mit einer neuen Tabelle, die diese Bank startet"""
    slot, gen, entries = tables(s0)
    b = banks(entries)
    struct.pack_into("<I", b[start][0], 20, max(g for _, g in b.values()) + 1)
    body = b"".join(bytes(e) for e in entries)
    head = struct.pack("<4sHHI", b"WMPT", 1, len(entries), gen + 1)
    sec = head + struct.pack("<I", crc32(head)) + body + struct.pack("<I", crc32(body))
    sec += b"\xff" * (0x1000 - len(sec))
    other = SLOTS[1 - SLOTS.index(slot)]
    return s0[:other] + sec + s0[other + 0x1000:]


def bank_size(entry):
    return struct.unpack_from("<I", entry[0], 16)[0]


def version(start, size):
    """Version der Firmware in einer Bank, None wenn sie nicht vollstaendig ist"""
    head = read_flash(start, HEAD)
    magic, sig, _, n, _ = struct.unpack_from("<4sIIII", head)
    if magic != b"MRVL" or sig != 0x2E9CF17B or not 0 < n <= 9:
        return None
    segs = [struct.unpack_from("<IIIII", head, 20 + 20 * i) for i in range(n)]
    end = max(off + ln for _, off, ln, _, _ in segs)
    if not HEAD <= end - TAIL < end <= size:
        return None
    # das Ende auch: nach einem abgebrochenen Update fehlt es
    tail = read_flash(start + end - TAIL, TAIL)
    known = KNOWN.get(hashlib.sha256(head + tail).hexdigest())
    if known and known[1] == end:
        return known[0]
    data = read_flash(start, end)
    if any(crc32(data[off:off + ln]) != c for _, off, ln, _, c in segs):
        return None
    m = re.search(rb"DGNWG02LM Firmware (\d+\.\d+\.\d+(?:-\w+)?(?: minimal| initial)?)", data)
    return m.group(1).decode() if m else "fremde Firmware"


def repair(name):
    if not os.path.isfile(name):
        raise Stop("Datei fehlt im Ordner: %s" % name)
    s0 = load(name)
    if len(s0) < BLOCK:
        raise Stop("%s ist keine Sicherung des ersten Blocks." % name)
    s0 = s0[:BLOCK]
    check_boot2(s0)
    b = banks(tables(s0)[2])
    print("\n!! Strom und ST-Link NICHT trennen, bis FERTIG erscheint.")
    if not write_blocks(0, s0):
        raise Stop("Immer noch nicht in Ordnung. Strom ANLASSEN, Kabel pruefen, noch einmal starten.")
    print("\nFERTIG: Beim naechsten Einschalten startet Bank %s." % BANKS[max(b, key=lambda s: b[s][1])])
    return 0


def main():
    os.chdir(os.path.dirname(os.path.abspath(__file__)))
    args = arguments()
    if len(args) == 2 and args[0] == "reparieren":
        return repair(args[1])
    if args != ["status"] and not (len(args) >= 2 and args[0] == "umschalten"):
        print(__doc__)
        return 2
    status = args[0] == "status"
    # zuerst nur die Tabellen, der ganze Block ist erst zum Schreiben noetig
    s0 = b"\xff" * SLOTS[0] + read_flash(SLOTS[0], 0x2000)
    b = banks(tables(s0)[2])
    active = max(b, key=lambda s: b[s][1])
    found = {s: version(s, bank_size(b[s])) for s in b}
    print()
    for s in sorted(b):
        print(">> Bank %s: %s%s" % (BANKS[s], found[s] or "keine vollstaendige Firmware",
                                    "   <- startet" if s == active else ""))
    if status:
        print("\nFERTIG: nur gelesen, nichts geschrieben.")
        return 0
    want = " ".join(args[1:])        # auch "0.8.1 initial"
    if found[active] == want:
        print("\nFERTIG: %s startet schon, es ist nichts zu tun." % want)
        return 0
    other = next(s for s in b if s != active)
    if found[other] != want:
        raise Stop("In der anderen Bank liegt nicht %s. Es wurde nichts geschrieben." % want)
    s0 = read_flash(0, BLOCK)
    check_boot2(s0)
    if max(banks(tables(s0)[2]).items(), key=lambda x: x[1][1])[0] != active:
        raise Stop("Zweimal gelesen, zwei Ergebnisse. Bitte die Kabel pruefen.")
    new = with_bank(s0, other)
    chk = banks(tables(new)[2])
    if max(chk, key=lambda s: chk[s][1]) != other:
        raise Stop("Interner Fehler in der neuen Tabelle. Es wurde nichts geschrieben.")
    save(BACKUP, s0)
    write_boot_block(new, BACKUP)
    print("\nFERTIG: Beim naechsten Einschalten startet %s aus Bank %s." % (want, BANKS[other]))
    print("ST-Link abziehen, 3,3-V-Netzteil kurz trennen und wieder anschliessen.")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except Stop as e:
        print("\nABBRUCH: %s" % e)
        sys.exit(1)
    finally:
        if os.path.exists("swd-tmp.cfg"):
            os.remove("swd-tmp.cfg")
