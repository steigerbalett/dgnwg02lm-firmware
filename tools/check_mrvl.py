#!/usr/bin/env python3
"""Check a Marvell WMSDK firmware image (MRVL) like the gateway firmware does."""
import struct, sys

def crc32_mrvl(data, crc=0):
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = (crc >> 1) ^ (0xEDB88320 if crc & 1 else 0)
    return crc

def check(path, part_size=0x96000):
    d = open(path, 'rb').read()
    magic, sig, t, cnt, entry = struct.unpack_from('<4sIIII', d, 0)
    ok = magic == b'MRVL' and sig == 0x2e9cf17b and 0 < cnt <= 9
    print(f'{path}: {len(d)} Bytes, magic {magic}, sig {sig:#x}, {cnt} Segmente, entry {entry:#x}')
    if not ok:
        print('  ERGEBNIS: FEHLER (kein MRVL-Image)')
        return False
    has_xip = False
    for i in range(cnt):
        ty, off, ln, la, crc = struct.unpack_from('<IIIII', d, 20 + i * 20)
        c = crc32_mrvl(d[off:off + ln])
        note = ''
        if 0x1f000000 <= la < 0x20000000:
            note = ' XIP ' + ('ok' if la - 0x1f000000 == off else 'FALSCH')
            ok &= la - 0x1f000000 == off
            if la <= entry < la + ln:
                has_xip = True
        print(f'  seg {i}: type {ty} off {off:#x} len {ln:#x} laddr {la:#x} crc {crc:#x} '
              f'{"ok" if c == crc else "FALSCH (" + hex(c) + ")"}{note}')
        ok &= c == crc and off >= 0xc8 and off + ln <= len(d)
    ok &= has_xip and len(d) <= part_size
    print('  Einsprung im XIP-Code:', has_xip, '| passt in Bank:', len(d) <= part_size)
    print('  ERGEBNIS:', 'OK' if ok else 'FEHLER')
    return ok

if __name__ == '__main__':
    sys.exit(0 if all(check(p) for p in sys.argv[1:]) else 1)
