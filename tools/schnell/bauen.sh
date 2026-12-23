#!/bin/sh
# lesen.c uebersetzen und als Hex-Zeilen fuer swd_basis.py (LESEN) ausgeben
cd "$(dirname "$0")"
T=$(mktemp -d)
arm-none-eabi-gcc -mcpu=cortex-m4 -mthumb -mfloat-abi=soft -Os -ffreestanding -nostdlib -Wall \
	-Wl,-Ttext=0x20010000 -Wl,--section-start=.start=0x20010000 -Wl,-e,start -o "$T/l.axf" lesen.c \
	-Wl,-T,/dev/stdin <<L || exit 1
SECTIONS { . = 0x20010000; .text : { *(.start) *(.text*) *(.rodata*) } /DISCARD/ : { *(.ARM*) *(.comment) } }
L
arm-none-eabi-objcopy -O binary "$T/l.axf" "$T/l.bin"
[ "$1" = "-d" ] && arm-none-eabi-objdump -d "$T/l.axf"
od -An -v -tx1 -w40 "$T/l.bin" | tr -d ' '
rm -r "$T"
