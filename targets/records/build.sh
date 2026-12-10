#!/usr/bin/env bash
# examples/records: a small record parser with one planted bug, for a first run.
NAME=records
source "$(dirname "$0")/../common.sh"
E=$ROOT/examples/records
afl_build c fuzz_records "$E/fuzz_records.c" "$E/records.c" -I"$E"
cp "$E"/seeds/* "$OUT/seeds/"
