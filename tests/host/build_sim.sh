#!/bin/sh
# Baut den Gateway-Simulator fuer Home Assistant. Aufruf: build_sim.sh <Ziel> [Optionen fuer gcc]
set -e
cd "$(dirname "$0")"
OUT=$1
shift
S=../../app/src
B=../../app/bearssl
O=$(mktemp -d)
V=$(sed -n 's/^VERSION ?= //p' ../../mw320/Makefile)
# ohne 64-Bit-Rechnung, damit derselbe Code laeuft wie auf dem Geraet
find $B/src -name '*.c' | xargs -P4 -I{} sh -c 'gcc -O1 -g -w -DBR_64=0 -DBR_INT128=0 -DBR_UMUL128=0 -DBR_LE_UNALIGNED=0 -DBR_BE_UNALIGNED=0 -I'$B'/inc -I'$B'/src '"$*"' -c {} -o '"$O"'/$(basename {} .c).o'
gcc -O1 -g -no-pie -DHOST_THREADS -DDGW_VERSION="\"$V\"" -DDGW_REPO='"test/repo"' -DDGW_SIGN_KEY='"../../mw320/tests/test_key.h"' -Wno-pointer-to-int-cast -Wno-int-to-pointer-cast -Iinc -I$S -I$B/inc "$@" -o "$OUT" \
	sim_ha.c sim_ha_net.c sim_ha_util.c $S/sounds.c $S/speaker.c $S/noise.c $S/rng.c $S/tls.c $S/alive.c $S/setup.c $S/rescue.c $S/guard.c $S/update.c $S/sign.c $S/lux.c $S/name.c $S/clock.c $S/wake.c $S/english.c "$O"/*.o -lpthread
