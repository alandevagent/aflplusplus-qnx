#!/bin/sh
# AFL++'s own checks (test/test-basic.sh, test/test-gcc-plugin.sh) for the QNX
# port: compile the upstream test programs here with afl-qcc, run the checks
# on a QNX target over ssh, and count the results.
#
#   source ~/qnx800/qnxsdp-env.sh
#   ./build.sh x86_64
#   tests/upstream-checks.sh x86_64 qnxvm        # qnxvm: an ssh host alias
#
# Leaves its files in /tmp/afl-checks on the target and removes them after.
set -eu

VARIANT=${1:-x86_64}
HOST=${2:-qnxvm}
HERE=$(cd "$(dirname "$0")/.." && pwd)
OUT=${OUT:-$HERE/out/qnx-$VARIANT}
WORK=${WORK:-${XDG_CACHE_HOME:-$HOME/.cache}/aflplusplus-qnx}
SRC=$WORK/host-$VARIANT          # patched upstream tree from build.sh
REMOTE=/tmp/afl-checks
case $VARIANT in
  x86_64) NM=ntox86_64-nm ;;
  aarch64le) NM=ntoaarch64-nm ;;
  *) echo "usage: $0 [x86_64|aarch64le] [ssh-host]" >&2; exit 2 ;;
esac
[ -x "$OUT/host/bin/afl-qcc" ] || { echo "error: run ./build.sh $VARIANT first" >&2; exit 2; }

B=$(mktemp -d)
trap 'rm -rf "$B"' EXIT
CC=$OUT/host/bin/afl-qcc
export AFL_QUIET=1

"$CC" -o "$B/test-instr.plain" "$SRC/test-instr.c"
"$CC" -o "$B/test-showmap-exit.plain" "$SRC/test/test-showmap-exit.c"
AFL_HARDEN=1 "$CC" -o "$B/test-compcov.harden" "$SRC/test/test-compcov.c"
echo foobar.c > "$B/instrumentlist.txt"
AFL_GCC_INSTRUMENT_FILE="$B/instrumentlist.txt" "$CC" -o "$B/test-compcov.ilist" "$SRC/test/test-compcov.c"
"$CC" -o "$B/test-persistent" "$SRC/utils/persistent_mode/persistent_demo.c"
"$CC" -fchecking -o "$B/test-setjmp" "$SRC/test/test-setjmp.c"

# Host half of test-gcc-plugin.sh's hardened check: the target has no nm.
if "$NM" "$B/test-compcov.harden" | grep -Eq 'stack_chk_fail|fstack-protector-all|fortified'; then
  HARDENED="PASS afl-qcc hardened mode is hardened (stack protector present)"
else
  HARDENED="FAIL afl-qcc hardened mode is hardened (stack protector present)"
fi

ssh -n "$HOST" "rm -rf $REMOTE && mkdir -p $REMOTE/bin"
scp -q "$OUT"/target/bin/* "$HOST:$REMOTE/bin/"
scp -q "$B"/test-* "$HERE/tests/target-checks.sh" "$HOST:$REMOTE/"
RESULTS=$( { echo "$HARDENED"; ssh -n "$HOST" "sh $REMOTE/target-checks.sh"; } )
ssh -n "$HOST" "rm -rf $REMOTE"

echo "$RESULTS"
pass=$(echo "$RESULTS" | grep -c '^PASS' || true)
fail=$(echo "$RESULTS" | grep -c '^FAIL' || true)
skip=$(echo "$RESULTS" | grep -c '^SKIP' || true)
echo
echo "QNX $VARIANT ($HOST): $pass passed, $fail failed, $skip skipped"
[ "$fail" -eq 0 ]
