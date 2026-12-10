#!/usr/bin/env bash
# Runs dev-can-linux's own driver tests against the driver built with rmsan, on a QNX target,
# with two virtual CAN devices (no hardware). Says how the tests went and whether rmsan or
# ASan reported anything in the driver.
#
#   targets/dev-can-linux/check.sh <ssh-host> [plain|rmsan]     (default: rmsan)
#
# "plain" runs the same tests against the ordinary build, to compare test results.
# TESTS names the test programs (default: baud, io and raw; the project's integrity tests
# measure floods and latency on real hardware and are left out).
# COUNT=1 also counts the messages rmsan looked at, to show that the check was active (it
# prints totals only).
# Run it while no ASan campaign is running on the target.
set -euo pipefail
HOST=${1:?usage: $0 <ssh-host> [plain|rmsan]}
MODE=${2:-rmsan}
TESTS=${TESTS:-driver-baud-tests driver-io-tests driver-raw-tests}
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
T=$ROOT/out/qnx-x86_64/targets/dev-can-linux
RES=$ROOT/out/qnx-x86_64/results/dev-can-linux-$MODE
REMOTE=/tmp/cancheck
BIN=dev-can-linux; RUN=""
if [ "$MODE" = rmsan ]; then BIN=dev-can-linux.rmsan; RUN="on -ad"; fi
[ -x "$T/$BIN" ] || { echo "error: run targets/dev-can-linux/build.sh first" >&2; exit 2; }

ssh -n "$HOST" "rm -rf $REMOTE && mkdir -p $REMOTE/lib $REMOTE/out"
scp -q "$T/$BIN" "$T"/tests/* "$HOST:$REMOTE/"
[ "$MODE" = rmsan ] && scp -q "$QNX_TARGET/x86_64/lib/libasan.so.8" "$HOST:$REMOTE/lib/"
# malloc_fill_byte=0: the ASan option this driver is run with in our setup.
# -q is the driver's quiet mode: it turns off its stdout and stderr, so the reports go to a
# file (RMSAN_LOG). RMSAN_KEEP_GOING: report every finding instead of stopping at the first.
ssh -n "$HOST" "cd $REMOTE && ulimit -c 0
export LD_LIBRARY_PATH=$REMOTE/lib ASAN_OPTIONS=symbolize=0:detect_leaks=0:abort_on_error=0:malloc_fill_byte=0 RMSAN_KEEP_GOING=1
export RMSAN_LOG=$REMOTE/out/driver.log
${COUNT:+export RMSAN_DEBUG=1}
$RUN ./$BIN -L 2 -q > out/driver.stderr 2>&1 &
unset RMSAN_LOG
i=0; while [ ! -e /dev/can0/rx0 ] && [ \$i -lt 30 ]; do sleep 1; i=\$((i+1)); done
export DRIVER_TEST_DEVICE0_RX0=/dev/can0/rx0 DRIVER_TEST_DEVICE0_TX0=/dev/can0/tx0 DRIVER_TEST_DEVICE1_RX0= DRIVER_TEST_DEVICE1_TX0=
for t in $TESTS; do timeout 180 ./\$t > out/\$t.log 2>&1; echo \"exit \$?\" >> out/\$t.log; done
[ -e /dev/can0/rx0 ] && echo alive > out/alive
slay -f $BIN > /dev/null 2>&1; true"
rm -rf "$RES" && mkdir -p "$RES"
scp -q -r "$HOST:$REMOTE/out/." "$RES/"
ssh -n "$HOST" "rm -rf $REMOTE"

echo "dev-can-linux ($MODE build), its own tests on $HOST:"
for f in "$RES"/driver-*-tests.log; do
  printf '  %-20s %s passed, %s failed, %s expectation(s) not met\n' "$(basename "$f" .log)" \
    "$(sed -n 's/^\[  PASSED  \] \([0-9]*\) test.*/\1/p' "$f")" \
    "$(sed -n 's/^\[  FAILED  \] \([0-9]*\) test.*/\1/p' "$f" | grep . || echo 0)" \
    "$(grep -c ': Failure$' "$f" || true)"
done
echo "  driver still running at the end: $([ -f "$RES/alive" ] && echo yes || echo no)"
touch "$RES/driver.log"
if [ -n "${COUNT:-}" ]; then
  # one "rmsan: rcvid ..." line per handled message; msglen below max means rmsan watched the bytes not received
  awk '/^rmsan: rcvid /{n++; for(i=1;i<NF;i++){if($i=="msglen")g=$(i+1); if($i=="max")m=$(i+1)}
       if($3!="0" && g+0<m+0)w++} END{printf "  messages rmsan checked: %d, with unreceived bytes it watched: %d\n", n, w}' "$RES/driver.log"
fi
echo "  rmsan reports: $(grep -c '^rmsan: read' "$RES/driver.log" || true)"
echo "  other ASan reports: $(grep 'ERROR: AddressSanitizer' "$RES/driver.log" | grep -v -c use-after-poison || true)"
