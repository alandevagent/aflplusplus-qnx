#!/usr/bin/env bash
# Make seed inputs for fuzz_zenoh_msg from zenoh-pico's own codec test (tests/z_msgcodec_test.c).
# The test encodes random messages of every kind and decodes them again; built natively with
# the decoders wrapped (ld --wrap), each buffer it decodes is saved with the harness's mode byte.
# Usage: seeds.sh <zenoh-pico source dir>   (writes targets/zenoh-pico/seeds/)
set -euo pipefail
SRC=${1:?zenoh-pico source dir}
HERE=$(cd "$(dirname "$0")" && pwd)
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

cat > "$TMP/wrap.c" <<'C'
#include <stdio.h>
#include "zenoh-pico/protocol/codec/network.h"
#include "zenoh-pico/protocol/codec/transport.h"
static int counts[3];
static void save(int mode, const _z_zbuf_t *zbf) {
  if (counts[mode] >= 12 || _z_zbuf_len(zbf) > 512) return;
  char name[64];
  snprintf(name, sizeof name, "seeds/m%d-%02d", mode, counts[mode]++);
  FILE *f = fopen(name, "wb");
  if (!f) return;
  fputc(mode, f);
  fwrite(_z_zbuf_get_rptr(zbf), 1, _z_zbuf_len(zbf), f);
  fclose(f);
}
z_result_t __real__z_scouting_message_decode(_z_scouting_message_t *, _z_zbuf_t *);
z_result_t __wrap__z_scouting_message_decode(_z_scouting_message_t *m, _z_zbuf_t *b) {
  save(0, b); return __real__z_scouting_message_decode(m, b);
}
z_result_t __real__z_transport_message_decode(_z_transport_message_t *, _z_zbuf_t *);
z_result_t __wrap__z_transport_message_decode(_z_transport_message_t *m, _z_zbuf_t *b) {
  save(1, b); return __real__z_transport_message_decode(m, b);
}
z_result_t __real__z_network_message_decode(_z_network_message_t *, _z_zbuf_t *, _z_arc_slice_t *, uintptr_t);
z_result_t __wrap__z_network_message_decode(_z_network_message_t *m, _z_zbuf_t *b, _z_arc_slice_t *a, uintptr_t k) {
  save(2, b); return __real__z_network_message_decode(m, b, a, k);
}
C

mapfile -t SOURCES < <(find "$SRC/src" -name '*.c' \( -path '*/system/*' -a ! -path '*/system/unix/*' \
  -a ! -path '*/system/common/*' \) -prune -o -name '*.c' -print | sort)
gcc -O0 -w -DZENOH_LINUX -DZ_BUILD_LOG=0 -I"$SRC/include" "$SRC/tests/z_msgcodec_test.c" "$TMP/wrap.c" \
  "${SOURCES[@]}" -lpthread -Wl,--wrap=_z_scouting_message_decode \
  -Wl,--wrap=_z_transport_message_decode -Wl,--wrap=_z_network_message_decode -o "$TMP/codec_test"
rm -rf "$HERE/seeds" && mkdir -p "$HERE/seeds"
(cd "$HERE" && "$TMP/codec_test" > /dev/null)
ls "$HERE/seeds" | wc -l
