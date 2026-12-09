#!/usr/bin/env bash
# Eclipse zenoh-pico 1.5.0 as ported by qnx-ports: fuzz its wire decoders.
NAME=zenoh-pico
REPO=https://github.com/qnx-ports/zenoh-pico.git
COMMIT=18958d763fa2da6de6fe15d252510687ef36cddf
source "$(dirname "$0")/../common.sh"

# Everything except the other platforms' system layers.
mapfile -t SOURCES < <(find "$SRC/src" -name '*.c' \( -path '*/system/*' -a ! -path '*/system/unix/*' \
  -a ! -path '*/system/common/*' \) -prune -o -name '*.c' -print | sort)
afl_build c fuzz_zenoh_msg "$HERE/fuzz_zenoh_msg.c" "${SOURCES[@]}" \
  -I"$SRC/include" -DZENOH_QNX -D_QNX_SOURCE -DZ_BUILD_LOG=0 -lsocket

# Seeds: a mode byte, then real messages (see seeds.sh for how they were made).
cp "$HERE"/seeds/* "$OUT/seeds/"
