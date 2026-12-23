#!/bin/sh
# Alle Teile im Emulator, zwei gleichzeitig. Als root, nach make EMU=1 und make EMU=1 INITIAL=1.
# Aufruf: alle.sh [<Python mit unicorn und aioesphomeapi>]
cd "$(dirname "$0")/.." || exit 1
PY=${1:-python3}
export PY
T=$(mktemp -d)
export T
teil() {
	DGW_NR=$1 "$PY" tests/$2 out $3 > "$T/$1" 2>&1
	c=$?
	echo "== $2 $3: $(grep -a "^ALLES OK\|FEHLER" "$T/$1" | tail -1)"
	[ $c = 0 ] || { cat "$T/$1"; echo "$2 $3" >> "$T/fehler"; }
}
teil 0 test_firmware.py einrichten
[ ! -f "$T/fehler" ] || { echo "Die anderen Teile brauchen die Einstellungen aus diesem, darum ist hier Schluss."; exit 1; }
{ for p in ha update github initial zigbee_ha dauer; do teil 1 test_firmware.py $p; done; teil 1 test_diagnose.py; } &
{ for p in zigbee wlan rueckfall gross gross_b wecker; do teil 2 test_firmware.py $p; done; } &
wait
teil 0 test_early.py               # belegt selbst alle Nummern
[ ! -f "$T/fehler" ] || { echo "Fehler in:"; cat "$T/fehler"; exit 1; }
echo "ALLES OK"
