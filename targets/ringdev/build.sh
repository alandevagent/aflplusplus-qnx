#!/usr/bin/env bash
# The example resource manager resmgr/example/ringdev.c, fuzzed through rmfuzz.
# RINGDEV_FIXED=1 builds the corrected code (targets/ringdev-fixed).
NAME=${RINGDEV_NAME:-ringdev}
source "$(dirname "$0")/../common.sh"

R=$ROOT/resmgr
# -fsanitize-recover and the --wrap flags are what rmsan needs (resmgr/rmsan.h).
FLAGS=(-DRINGDEV_NO_MAIN -I"$R" -I"$R/example" -fsanitize-recover=address $(cat "$R/rmsan.ldflags") -Wl,--wrap=pulse_attach)
[ -n "${RINGDEV_FIXED:-}" ] && FLAGS+=(-DRINGDEV_FIXED)

# rmfuzz.c is the harness object; it pulls the target description and ringdev from the archive.
afl_build c fuzz_ringdev "$R/rmfuzz.c" "$R/rmsan.c" "$R/example/fuzz_ringdev.c" "$R/example/ringdev.c" "${FLAGS[@]}"

# The resource manager on its own, to try by hand: ringdev & echo hi > /dev/ring; cat /dev/ring
#   ringdev        as a user would build it
#   ringdev.asan   with ASan
#   ringdev.rmsan  with ASan and rmsan's message-bounds check, linked in with no source change
#   ringclient     a client for it
QCC=(qcc -Vgcc_nto"$VARIANT" -g -I"$R" -I"$R/example" ${RINGDEV_FIXED:+-DRINGDEV_FIXED})
ASAN=(-O1 -fsanitize=address -fsanitize-recover=address "$ROOT/targets/asan-tsd-shim.c" -lasan)
"${QCC[@]}" -O2 "$R/example/ringdev.c" -o "$OUT/ringdev"
"${QCC[@]}" "$R/example/ringdev.c" "${ASAN[@]}" -o "$OUT/ringdev.asan"
"${QCC[@]}" "$R/example/ringdev.c" "$R/rmsan.c" "$R/rmsan_hook.c" "${ASAN[@]}" \
  $(cat "$R/rmsan.ldflags" "$R/rmsan-hook.ldflags") -o "$OUT/ringdev.rmsan"
"${QCC[@]}" -O2 "$R/example/ringclient.c" -o "$OUT/ringclient"

# How afl-qnx starts the driver on its own, to send findings to it from outside as an
# ordinary user ({path} is where it registers)
echo 'ringdev.rmsan {path}' > "$OUT/standalone"

# rmsan needs ASan to carry on after a report it allows; run-target.sh adds this for afl-fuzz
echo halt_on_error=0 > "$OUT/asan-options"

# Seeds, in rmfuzz's input format (see resmgr/rmfuzz.c)
s=$OUT/seeds
printf '\x02\x05\x00hello\x06\x00\x00\x03\x10\x00' > "$s/write-read"
printf '\x04\x01\x0c\x00' > "$s/stats"
printf '\x04\x00\x04\x00\x80\x00\x00\x00' > "$s/resize"
printf '\x04\x02\x10\x00abc' > "$s/tag"
printf '\x02\x03\x00abc\x07\x03\x03\x10\x00' > "$s/clear"
# format 2: raw messages whose headers match what is sent
printf '\x09\x00\x04\x00\x04\x00\x80\x00\x00\x00' > "$s/raw-resize"
printf '\x08\x03\x00\x00\x03\x00abc\x0f\x00\x00\x02\x00hi' > "$s/raw-write"
printf '\x02\x04\x00abcd\x0b\x00\xf0\x01\x00\x08\x00\x01\x00\x00\x00\x02\x00\x00\x00' > "$s/peek"
printf '\x02\x05\x00hello\x0e\x00\x02\x00\x00\x00\x03\x10\x00' > "$s/expire"
printf '\x02\x02\x00hi\x07\x04\x07\x03\x07\x04' > "$s/wait"
