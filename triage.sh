#!/usr/bin/env bash
# Group a campaign's crashes by where they happen.
#
#   ./triage.sh <name> <ssh-host> <crash dir on this host> [asan|plain] [variant]
#
# asan (default): replays each input through the ASan build on the target and symbolises the
#   report with the SDK's addr2line. Finds memory errors that do not crash on their own. Run it
#   while no ASan campaign is running: each ASan process takes about 1.8 GB on QNX.
# plain: replays through the plain build and reads the core that QNX's dumper writes with the
#   SDK's gdb. For aborts and segfaults.
# Prints one line per distinct crash site (kind, the innermost frames in the target's own
# code) with a count and one input that reproduces it.
set -euo pipefail
NAME=${1:?usage: $0 <name> <ssh-host> <crash dir> [asan|plain] [variant]}
HOST=${2:?ssh host}
CRASHES=${3:?crash dir}
MODE=${4:-asan}
VARIANT=${5:-x86_64}
ROOT=$(cd "$(dirname "$0")" && pwd)
T=$ROOT/out/qnx-$VARIANT/targets/$NAME
NTO=nto${VARIANT%le}
BIN=$(cd "$T" && ls fuzz_* | grep -v '\.plain$' | head -1)
[ "$MODE" = plain ] && BIN=$BIN.plain
REMOTE=/tmp/triage-$NAME
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

ssh -n "$HOST" "rm -rf $REMOTE && mkdir -p $REMOTE/in $REMOTE/lib $REMOTE/out"
scp -q "$T/$BIN" "$HOST:$REMOTE/"
scp -q "$CRASHES"/id* "$HOST:$REMOTE/in/"
if [ "$MODE" = asan ]; then
  EXTRA=""   # ASan options the target needs (resmgr targets: halt_on_error=0 for rmsan)
  [ -f "$T/asan-options" ] && EXTRA=":$(cat "$T/asan-options")"
  scp -q "$QNX_TARGET/$VARIANT/lib/libasan.so.8" "$HOST:$REMOTE/lib/"
  # No core files: the dumper would write each ASan process's ~1.8 GB and fill the disk.
  ssh -n "$HOST" "ulimit -c 0; cd $REMOTE && for f in in/*; do i=\$(basename \"\$f\" | cut -d, -f1);
    LD_LIBRARY_PATH=$REMOTE/lib ASAN_OPTIONS=symbolize=0:detect_leaks=0:abort_on_error=0$EXTRA on -ad ./$BIN \"\$f\" \
      > out/\$i.log 2>&1; done; true"
else
  # The dumper names cores after the program, so move each one aside.
  ssh -n "$HOST" "cd $REMOTE && for f in in/*; do i=\$(basename \"\$f\" | cut -d, -f1);
    ./$BIN \"\$f\" > /dev/null 2>&1; mv /data/var/dumper/$BIN.core out/\$i.core 2>/dev/null || true; done"
fi
scp -q -r "$HOST:$REMOTE/out" "$TMP/" || true
ssh -n "$HOST" "rm -rf $REMOTE"

# frames <file>: "function@file:line" for the target's own frames, innermost first.
# Frames after #0 are return addresses: look up the byte before, which is in the call.
asan_frames() {
  grep -E "^ +#[0-9]+ 0x[0-9a-f]+ +\(.*/$BIN\+0x[0-9a-f]+\)" "$1" |
    sed -E 's/^ +#([0-9]+) .*\+(0x[0-9a-f]+)\)$/\1 \2/' |
    while read -r n off; do
      [ "$n" -gt 0 ] && off=$(printf '0x%x' $((off - 1)))
      echo "$off"
    done | "$NTO-addr2line" -f -C -s -e "$T/$BIN" | paste -d@ - -
}
core_frames() {
  "$NTO-gdb" -q -batch -ex "set sysroot $QNX_TARGET/$VARIANT" -ex bt "$T/$BIN" "$1" 2>/dev/null |
    grep -E '^#' | sed -E 's/^#[0-9]+ +(0x[0-9a-f]+ in )?//; s/ \(.*\) at .*\/([^/]+:[0-9]+)$/@\1/; s/ \(.*$//'
}

for f in "$TMP"/out/*; do
  [ -f "$f" ] || continue
  id=$(basename "${f%.*}")
  if [ "$MODE" = asan ]; then
    # (grep finding nothing must not end the script under set -e / pipefail: hence || true)
    kind=$(grep -m1 -oE 'ERROR: AddressSanitizer: [A-Za-z-]+' "$f" | awk '{print $3}' || true)
    # READ or WRITE, not the size: one bug overflows by different amounts
    access=$(grep -m1 -oE '(READ|WRITE) of size [0-9]+' "$f" | awk '{print $1}' || true)
    [ -n "$kind" ] || kind="no-asan-report"
    # rmsan (resmgr/rmsan.h) reports through ASan; name the finding for what it is
    if grep -q '^rmsan: read' "$f"; then kind="read-past-received-message (rmsan)"; fi
    kind="$kind${access:+ $access}"
    frames=$(asan_frames "$f" || true)
  else
    kind="sig $(ls "$CRASHES" | grep -m1 "^$id," | sed -E 's/.*sig:([0-9]+).*/\1/' || true)"
    frames=$(core_frames "$f" || true)
  fi
  frames=$(echo "$frames" | grep -v -E '^(SignalKill|abort|__assert|LLVMFuzzerTestOneInput|ExecuteFilesOnyByOne|LLVMFuzzerRunDriver|main|__wrap_[A-Za-z_0-9]*)@|^(SignalKill|abort|__assert|main)$|aflpp_driver' |
    awk '{print} /^serve@rmfuzz\.c/{exit}' | head -4 | paste -sd' ' - || true)
  echo "$kind|$frames|$id"
done | sort | awk -F'|' '{k=$1"|"$2; n[k]++; if (!(k in ex)) ex[k]=$3}
  END {for (k in n) {split(k, p, "|"); printf "%3d  %s\n     %s\n     e.g. %s\n", n[k], p[1], p[2], ex[k]}}'
