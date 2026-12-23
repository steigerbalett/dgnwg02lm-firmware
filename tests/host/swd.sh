#!/bin/sh
# Tests der Skripte tools/swd_*.py.  Aufruf: DGW_PYTHON=<Python mit unicorn> tests/host/swd.sh <out> [<gateway-sicherung.bin>]
cd "$(dirname "$0")" || exit 1
OUT=$1
shift
T=$(mktemp -d)
for t in klein gross; do
	{ TEIL=$t "${DGW_PYTHON:-python3}" test_swd.py "$OUT/dgw/dgw.bin" "$OUT/dgw-initial/dgw-initial.bin" "$@" 2>&1; echo $? > "$T/$t.ende"; } > "$T/$t" &
done
wait
cat "$T/klein" "$T/gross"
[ "$(cat "$T/klein.ende" "$T/gross.ende" | tr -d '\n')" = 00 ]
