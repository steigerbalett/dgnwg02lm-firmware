#!/usr/bin/env python3
"""Packt die Firmware des WLAN-Chips so, wie der Treiber sie aus dem Flash liest.
Aufruf: wlanfw.py <mw30x_uapsta_*.bin> <Ziel>"""
import lzma
import struct
import sys

raw = open(sys.argv[1], "rb").read()
# der Entpacker im Chip kann hoechstens 32 KB Woerterbuch und nur CRC32
x = lzma.compress(raw, format=lzma.FORMAT_XZ, check=lzma.CHECK_CRC32, filters=[
    {"id": lzma.FILTER_LZMA2, "preset": 9 | lzma.PRESET_EXTREME, "dict_size": 32768}])
assert lzma.decompress(x) == raw
open(sys.argv[2], "wb").write(b"WLFW" + struct.pack("<I", len(x)) + x)
print("WLAN-Firmware: %d Bytes, gepackt %d" % (len(raw), len(x) + 8))
