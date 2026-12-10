#!/usr/bin/env bash
# The example resource manager resmgr/example/ringdev.c, fuzzed through rmfuzz.
# RINGDEV_FIXED=1 builds the corrected code (targets/ringdev-fixed).
NAME=${RINGDEV_NAME:-ringdev}
source "$(dirname "$0")/../common.sh"

R=$ROOT/resmgr
FLAGS=(-DRINGDEV_NO_MAIN -I"$R" -I"$R/example")
[ -n "${RINGDEV_FIXED:-}" ] && FLAGS+=(-DRINGDEV_FIXED)

# rmfuzz.c is the harness object; it pulls the target description and ringdev from the archive.
afl_build c fuzz_ringdev "$R/rmfuzz.c" "$R/example/fuzz_ringdev.c" "$R/example/ringdev.c" "${FLAGS[@]}"

# The resource manager on its own, to try by hand: ringdev & echo hi > /dev/ring; cat /dev/ring
qcc -Vgcc_nto"$VARIANT" -O2 -g "${FLAGS[@]:2}" "$R/example/ringdev.c" -o "$OUT/ringdev"

# Seeds, in rmfuzz's input format (see resmgr/rmfuzz.c)
s=$OUT/seeds
printf '\x02\x05\x00hello\x06\x00\x00\x03\x10\x00' > "$s/write-read"
printf '\x04\x01\x0c\x00' > "$s/stats"
printf '\x04\x00\x04\x00\x80\x00\x00\x00' > "$s/resize"
printf '\x04\x02\x10\x00abc' > "$s/tag"
printf '\x02\x03\x00abc\x07\x03\x03\x10\x00' > "$s/clear"
