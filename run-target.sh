#!/usr/bin/env bash
# Fuzz one built target on a QNX target over ssh and bring the results home.
#
#   ./run-target.sh <name> <ssh-host> <seconds> [asan|plain] [variant]
#
# Needs targets/<name>/build.sh to have run. Results land in
# out/qnx-<variant>/results/<name>-<mode>/ (fuzzer_stats, crashes/, hangs/, the fuzzer log).
set -euo pipefail

NAME=${1:?usage: $0 <name> <ssh-host> <seconds> [asan|plain] [variant]}
HOST=${2:?ssh host}
SECS=${3:?seconds}
MODE=${4:-asan}
VARIANT=${5:-x86_64}
ROOT=$(cd "$(dirname "$0")" && pwd)
OUT=$ROOT/out/qnx-$VARIANT
T=$OUT/targets/$NAME
RES=$OUT/results/$NAME-$MODE
REMOTE=/tmp/afl-$NAME-$MODE

case $VARIANT in x86_64) LIBDIR=x86_64 ;; aarch64le) LIBDIR=aarch64le ;; *) exit 2 ;; esac
BIN=$(cd "$T" && ls fuzz_* | grep -v '\.plain$' | head -1)
[ -n "$BIN" ] || { echo "error: run targets/$NAME/build.sh first" >&2; exit 2; }
[ "$MODE" = plain ] && BIN=$BIN.plain

ssh -n "$HOST" "rm -rf $REMOTE && mkdir -p $REMOTE/lib $REMOTE/in"
scp -q "$OUT/target/bin/afl-fuzz" "$T/$BIN" "$HOST:$REMOTE/"
scp -q "$T"/seeds/* "$HOST:$REMOTE/in/"
[ -f "$T/dict" ] && scp -q "$T/dict" "$HOST:$REMOTE/"
ENV="AFL_NO_UI=1 AFL_SKIP_CPUFREQ=1"
RUN="./afl-fuzz"
if [ "$MODE" = asan ]; then
  scp -q "$QNX_TARGET/$LIBDIR/lib/libasan.so.8" "$HOST:$REMOTE/lib/"
  ENV="$ENV LD_LIBRARY_PATH=$REMOTE/lib"
  # A target may need ASan options of its own (resmgr targets: halt_on_error=0 for rmsan).
  # afl-fuzz then sets none itself, so its usual ones are given here too.
  if [ -f "$T/asan-options" ]; then
    ENV="$ENV ASAN_OPTIONS=abort_on_error=1:symbolize=0:detect_leaks=0:malloc_context_size=0:allocator_may_return_null=1:handle_segv=0:handle_sigbus=0:handle_abort=0:handle_sigfpe=0:handle_sigill=0:detect_odr_violation=0:detect_stack_use_after_return=0:check_initialization_order=0:$(cat "$T/asan-options")"
  fi
  RUN="on -ad ./afl-fuzz"   # ASan on QNX needs address-space randomisation off
fi
DICT=""
[ -f "$T/dict" ] && DICT="-x dict"

echo "fuzzing $NAME ($MODE) on $HOST for ${SECS}s"
ssh -n "$HOST" "cd $REMOTE && $ENV $RUN -m none -t 2000 $DICT -i in -o out -V $SECS -- ./$BIN > fuzz.log 2>&1" || true

rm -rf "$RES" && mkdir -p "$RES"
scp -q -r "$HOST:$REMOTE/out/default/crashes" "$HOST:$REMOTE/out/default/hangs" \
  "$HOST:$REMOTE/out/default/fuzzer_stats" "$HOST:$REMOTE/fuzz.log" "$RES/" || true
ssh -n "$HOST" "rm -rf $REMOTE"
grep -E '^(run_time|corpus_count|bitmap_cvg|saved_crashes|saved_hangs) ' "$RES/fuzzer_stats" || {
  echo "no stats; the fuzzer log ends with:"; tail -5 "$RES/fuzz.log"; exit 1; }
