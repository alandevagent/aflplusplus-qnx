#!/usr/bin/env bash
# cJSON 1.7.18 as ported by qnx-ports.
NAME=cJSON
REPO=https://github.com/qnx-ports/cJSON.git
COMMIT=d224c53cb5865b4c434f6d444b8405ca97d7f7cb
source "$(dirname "$0")/../common.sh"

afl_build c fuzz_cjson "$HERE/fuzz_cjson.c" "$SRC/cJSON.c" "$SRC/cJSON_Utils.c" -I"$SRC" -lm

cp "$SRC"/fuzzing/inputs/test* "$OUT/seeds/"
cp "$SRC/fuzzing/json.dict" "$OUT/dict"
