#!/usr/bin/env python3
"""Macht aus dem ELF des Linkers die Datei fuer den Bootloader des 88MW300.
Aufruf: mkbin.py <dgw.axf> <dgw.bin>

Aufbau: "MRVL", 0x2E9CF17B, Zeit, Anzahl, Einsprung, dann je Teil 20 Bytes
(Art 2, Stelle in der Datei, Laenge, Adresse, CRC32), ab 0xc8 die Teile selbst."""
import os
import struct
import subprocess
import sys
import zlib

XIP, HEAD = 0x1F000000, 0xC8


def crc32(b):
    """wie in der Hardware des Chips: Start 0, kein Umdrehen am Ende"""
    return zlib.crc32(b, 0xFFFFFFFF) ^ 0xFFFFFFFF


def main():
    elf = open(sys.argv[1], "rb").read()
    assert elf[:6] == b"\x7fELF\x01\x01"
    entry, phoff = struct.unpack_from("<II", elf, 24)
    phsize, phnum = struct.unpack_from("<HH", elf, 42)
    parts = []
    for i in range(phnum):
        t, off, va, pa, fsz = struct.unpack_from("<IIIII", elf, phoff + i * phsize)
        if t == 1 and fsz:
            parts.append((pa, elf[off:off + fsz]))
    # zuerst, was der Bootloader ins RAM laedt, dann der Code im Flash an seiner Stelle
    ram = sorted(p for p in parts if not XIP <= p[0] < XIP + 0x1000000)
    xip = sorted(p for p in parts if XIP <= p[0] < XIP + 0x1000000)
    assert len(xip) == 1, "genau ein Teil im Flash erwartet"
    out, segs = bytearray(b"\xff" * HEAD), []

    def add(addr, data):
        data += b"\0" * (-len(data) % 4)
        segs.append(struct.pack("<IIIII", 2, len(out), len(data), addr, crc32(data)))
        out.extend(data)

    first = [p for p in ram if p[0] < 0x20000000]
    for p in first:
        add(*p)
    gap = xip[0][0] - XIP - len(out)
    assert gap >= 0, "der Code im Flash ueberschneidet sich mit dem Teil davor"
    out.extend(b"\xff" * gap)
    add(*xip[0])
    for p in ram[len(first):]:
        add(*p)
    assert len(segs) <= 9
    t = int(os.environ.get("SOURCE_DATE_EPOCH", "0")) or int(__import__("time").time())
    struct.pack_into("<4sIIII", out, 0, b"MRVL", 0x2E9CF17B, t, len(segs), entry)
    for i, s in enumerate(segs):
        out[20 + 20 * i:40 + 20 * i] = s
    open(sys.argv[2], "wb").write(out)
    print("%s: %d Bytes, %d Teile" % (sys.argv[2], len(out), len(segs)))


if __name__ == "__main__":
    main()
