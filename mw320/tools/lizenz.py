#!/usr/bin/env python3
"""LIZENZ.txt fuer die fertige .bin: die Lizenz der Firmware, dahinter die Texte aller offenen
Teile, die darin stecken. Die Texte kommen aus den Quellen, mit denen gebaut wurde.

Aufruf: lizenz.py <LIZENZ-BIN.txt> <SDK> <FreeRTOS-Kernel> <lwip> <paho> <mini: 0|1> <LIZENZ.txt>"""
import glob, os, re, sys

own, sdk, kernel, lwip, mqtt, mini, out = sys.argv[1:]


def head(path):
    """der Kommentar am Anfang einer Datei, der den Vermerk enthaelt"""
    t = open(path, encoding="utf-8", errors="replace").read()
    for c in re.findall(r"/\*.*?\*/", t, re.S)[:4]:
        if "opyright" in c:
            c = re.sub(r"^/\*+|\*+/$", "", c.strip())
            return "\n".join(re.sub(r"^\s*\*? ?", "", l, count=1) for l in c.splitlines()).strip()
    sys.exit(f"{path}: kein Vermerk gefunden")


def text(path):
    return open(path, encoding="utf-8", errors="replace").read().strip()


def newlib():
    for f in ("/usr/share/doc/libnewlib-arm-none-eabi/copyright", *glob.glob("/usr/share/doc/libnewlib*/copyright")):
        if os.path.isfile(f):
            return text(f)
    sys.exit("Lizenztexte der newlib nicht gefunden (Paket libnewlib-arm-none-eabi)")


parts = [
    ("FreeRTOS Kernel (https://www.FreeRTOS.org), MIT License", head(f"{kernel}/tasks.c")),
    ("lwIP, BSD License", text(f"{lwip}/COPYING")),
    ("lwIP port for FreeRTOS", head(f"{lwip}/contrib/ports/freertos/sys_arch.c")),
    ("CMSIS, BSD License", head(f"{sdk}/sdk/src/incl/sdk/drivers/mw300/core_cm4.h")),
    ("XZ Embedded by Lasse Collin and Igor Pavlov", "Public domain."),
]
if mini == "0":
    parts += [
        ("lwIP SNTP client", head(f"{lwip}/src/apps/sntp/sntp.c")),
        ("Eclipse Paho MQTT C/C++ client for Embedded platforms, used under the Eclipse Distribution License",
         head(f"{mqtt}/MQTTPacket/src/MQTTPacket.c") + "\n\n" + text(f"{mqtt}/edl-v10")),
        ("BearSSL, MIT License", text(os.path.join(os.path.dirname(own), "../app/bearssl/LICENSE.txt"))),
        ("Numbers of messages and fields from api.proto of aioesphomeapi, MIT License",
         "Copyright (c) 2018 Otto Winter\n\nThe terms are those of the MIT License as printed above for BearSSL."),
        ("Recordings of a dog and a rooster",
         "Excerpts from \"Dog Barks.wav\" by UnderlinedDesigns (https://freesound.org/s/191687/) and\n\"Cock-a-doodle-doo\" by cocoricosound "
         "(https://freesound.org/s/208021/), both CC0 1.0. Taken from ESC-10,\npart of ESC-50 by Karol J. Piczak (https://github.com/karolpiczak/ESC-50), "
         "Creative Commons Attribution 3.0\nUnported (https://creativecommons.org/licenses/by/3.0/). Shortened, filtered, resampled and compressed."),
    ]
parts += [("newlib, C library of the toolchain. The GNU licenses named in this text apply to parts that are not in the "
           "Firmware.\nlibgcc is used under the GCC Runtime Library Exception.", newlib())]

t = text(own) + "\n\n\nOPEN SOURCE SOFTWARE IN THE FIRMWARE\n"
for name, lic in parts:
    t += "\n\n" + "-" * 90 + "\n" + name + "\n" + "-" * 90 + "\n\n" + lic + "\n"
open(out, "w", encoding="utf-8").write(t)
print(f"{out}: {len(parts)} offene Teile")
