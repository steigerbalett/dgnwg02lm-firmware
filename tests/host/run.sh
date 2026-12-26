#!/bin/sh
# Host-Tests der Firmware-Logik (Linux, gcc mit AddressSanitizer).
# Aufruf: tests/host/run.sh <dgw.bin> [<LumiRouter-DGNWG02LM.bin>]
# Ohne die Router-Firmware nehmen die Tests einen Ersatz (ersatz.py).
set -e
cd "$(dirname "$0")"
S=../../app/src
python3 test_page.py
CF="-O1 -g -fsanitize=address,undefined -Iinc -I$S"
T=${TMPDIR:-/tmp}
gcc $CF -o "$T/dgw_test_ota" test_ota.c stubs.c $S/ota.c $S/layout.c $S/sounds.c $S/util.c
gcc $CF -o "$T/dgw_test_web" test_web.c $S/util.c $S/name.c $S/english.c
gcc $CF -o "$T/dgw_test_mini" test_mini.c $S/util.c $S/name.c
gcc $CF -o "$T/dgw_test_name" test_name.c $S/util.c
gcc $CF -o "$T/dgw_test_jn" test_jn.c stubs_jn.c $S/jn5169.c $S/util.c
gcc -O1 -g -no-pie -Wno-pointer-to-int-cast -Iinc -I$S -o "$T/dgw_test_audio" test_audio.c $S/speaker.c $S/english.c -lm
gcc $CF -o "$T/dgw_test_speaker" test_speaker.c $S/speaker.c -lm
gcc $CF -o "$T/dgw_test_led" test_led.c $S/english.c
gcc $CF -o "$T/dgw_test_english" test_english.c $S/english.c
gcc $CF -o "$T/dgw_test_snd" test_snd.c $S/util.c
gcc $CF -o "$T/dgw_test_rescue" test_rescue.c
gcc $CF -o "$T/dgw_test_alive" test_alive.c
gcc $CF -DDGW_MINI -o "$T/dgw_test_alive_mini" test_alive.c
gcc $CF -o "$T/dgw_test_guard" test_guard.c
gcc $CF -o "$T/dgw_test_update" test_update.c
gcc $CF -o "$T/dgw_test_clock" test_clock.c
gcc $CF -o "$T/dgw_test_wake" test_wake.c $S/clock.c $S/english.c
gcc $CF -o "$T/dgw_test_sensor" test_sensor.c
gcc $CF -o "$T/dgw_test_mqtt" test_mqtt.c $S/util.c $S/english.c
export ASAN_OPTIONS=detect_leaks=0
if [ -z "$2" ]; then
	python3 ersatz.py "$T/dgw_router.bin"
	set -- "$1" "$T/dgw_router.bin"
fi
"$T/dgw_test_ota" "$1" | grep -v '^\[ota\]\|^\[dgw\]'
"$T/dgw_test_web"
"$T/dgw_test_english"
"$T/dgw_test_mini"
"$T/dgw_test_name" | grep -v "^\[dgw\]"
"$T/dgw_test_jn" "$2"
"$T/dgw_test_audio"
"$T/dgw_test_speaker"
"$T/dgw_test_snd"
"$T/dgw_test_led"
"$T/dgw_test_rescue"
"$T/dgw_test_alive"
"$T/dgw_test_alive_mini"
"$T/dgw_test_sensor"
"$T/dgw_test_guard" | grep -v "^\[dgw\]"
"$T/dgw_test_update" | grep -v "^\[update\]"
"$T/dgw_test_clock" | grep -v "^\[uhr\]"
"$T/dgw_test_wake" | grep -v "^\[uhr\]\|^\[wecker\]"
"$T/dgw_test_mqtt" | python3 test_mqtt.py
# Signatur, direkte Verbindung und Sprachausgabe: Python mit tests/requirements.txt
if [ -n "$DGW_PYTHON" ]; then
	B=../../app/bearssl/src
	gcc $CF -w -DBR_64=0 -DBR_INT128=0 -DBR_UMUL128=0 -DBR_LE_UNALIGNED=0 -DBR_BE_UNALIGNED=0 -I$B/../inc -I$B \
		-o "$T/dgw_test_sign" test_sign.c $B/ec/*.c $B/int/*.c $B/codec/*.c $B/hash/*.c
	"$DGW_PYTHON" test_sign.py "$T/dgw_test_sign"
	./build_sim.sh "$T/dgw_sim_ha" -fsanitize=address,undefined
	"$DGW_PYTHON" test_api.py "$T/dgw_sim_ha"
fi
# Den fertigen ARM-Code pruefen die Tests in mw320/tests.
