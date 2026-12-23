"""Ersatz fuer die Router-Firmware des Zigbee-Chips, die run.sh braucht: Kopf und Zufall.
Aufruf: python3 ersatz.py <router.bin>"""
import random, sys
r = random.Random(1)
open(sys.argv[1], "wb").write(bytes.fromhex("0f03000b123456781122334455667788") + bytes(r.randrange(256) for _ in range(150000)))
