#!/usr/bin/env bash
# Checks rmfuzz and rmsan on a QNX target: every planted bug in the example driver is
# reported, the corrected driver is clean, and ordinary use raises nothing.
#
#   resmgr/test.sh <ssh-host> [variant]
#
# Needs ./build.sh to have run and the QNX SDP environment. Takes about two minutes.
# Run it while no ASan campaign is running on the target.
set -euo pipefail
HOST=${1:?usage: $0 <ssh-host> [variant]}
VARIANT=${2:-x86_64}
ROOT=$(cd "$(dirname "$0")/.." && pwd)
T=$ROOT/out/qnx-$VARIANT/targets
REMOTE=/tmp/rmtest
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"; ssh -n "$HOST" "rm -rf $REMOTE" 2>/dev/null || true' EXIT

"$ROOT/targets/ringdev/build.sh" "$VARIANT" > /dev/null
RINGDEV_FIXED=1 RINGDEV_NAME=ringdev-fixed "$ROOT/targets/ringdev/build.sh" "$VARIANT" > /dev/null

# One input per planted bug, in rmfuzz's format (resmgr/rmfuzz.c), and what must be reported
# (patterns separated by ';' must all be in the output).
b=$TMP/bugs && mkdir "$b"
fill() { head -c "$1" /dev/zero | tr '\0' 'A'; }
{ printf '\x02\x41\x00'; fill 65; } > "$b/1"
{ printf '\x02\x40\x00'; fill 64; printf '\x04\x00\x04\x00\x08\x00\x00\x00\x03\x40\x00'; } > "$b/2"
{ printf '\x04\x02\x20\x00'; fill 32; } > "$b/3"
printf '\x09\x00\x04\x00\x00\x00' > "$b/4"
printf '\x02\x02\x00hi\x0e\x00\x09\x00\x00\x00' > "$b/5"
printf '\x07\x04\x02\x01\x00x' > "$b/6"
printf '\x02\x04\x00abcd\x0b\x00\xf0\x01\x00\x08\x00\xff\xff\xff\xff\x02\x00\x00\x00' > "$b/7"
printf '\x02\x04\x00abcd\x0b\x00\xf0\x01\x00\x00\x00' > "$b/7-short"
declare -A WANT=(
  [1]='heap-buffer-overflow;^WRITE of size 1 '
  [2]='heap-buffer-overflow;^READ of size 1 '
  [3]='global-buffer-overflow;^WRITE of size 32 '
  [4]='rmsan: read of 4 byte\(s\) at offset 16 .* sent only 16'
  [5]='negative-size-param'
  [6]='heap-use-after-free'
  [7]='AddressSanitizer: (SEGV|heap-buffer-overflow|unknown-crash)'
  [7-short]='rmsan: read of 4 byte\(s\) at offset 8 .* sent only 8'
)

ssh -n "$HOST" "rm -rf $REMOTE && mkdir -p $REMOTE/lib $REMOTE/fixed $REMOTE/bugs $REMOTE/seeds $REMOTE/out"
scp -q "$T"/ringdev/{fuzz_ringdev,fuzz_ringdev.plain,ringdev.asan,ringdev.rmsan,ringclient} "$HOST:$REMOTE/"
scp -q "$T"/ringdev-fixed/{fuzz_ringdev,ringdev.rmsan} "$HOST:$REMOTE/fixed/"
scp -q "$b"/* "$HOST:$REMOTE/bugs/"
scp -q "$T"/ringdev/seeds/* "$HOST:$REMOTE/seeds/"
scp -q "$QNX_TARGET/$VARIANT/lib/libasan.so.8" "$HOST:$REMOTE/lib/"

# On the target: run everything, keep each output in out/. (No cores: an ASan process's is ~1.8 GB.)
ssh -n "$HOST" "cd $REMOTE && ulimit -c 0
export LD_LIBRARY_PATH=$REMOTE/lib ASAN_OPTIONS=symbolize=0:detect_leaks=0:abort_on_error=0
for f in bugs/* seeds/*; do n=\$(echo \$f | tr / -)
  on -ad ./fuzz_ringdev \$f > out/buggy-\$n 2>&1; echo \"rc=\$?\" >> out/buggy-\$n
  on -ad ./fixed/fuzz_ringdev \$f > out/fixed-\$n 2>&1; echo \"rc=\$?\" >> out/fixed-\$n
done
./fuzz_ringdev.plain bugs/4 > out/plain-4 2>&1; echo \"rc=\$?\" >> out/plain-4
for f in seeds/*; do n=\$(echo \$f | tr / -)   # as afl-fuzz runs it when given no ASAN_OPTIONS
  ASAN_OPTIONS=\$ASAN_OPTIONS:halt_on_error=1 on -ad ./fuzz_ringdev \$f > out/halt-\$n 2>&1; echo \"rc=\$?\" >> out/halt-\$n
done
serve() { # <name> <server binary> <client mode>
  on -ad ./\$2 /dev/rmtest > out/\$1.server 2>&1 &
  i=0; while [ ! -e /dev/rmtest ] && [ \$i -lt 20 ]; do sleep 1; i=\$((i+1)); done
  ./ringclient /dev/rmtest \$3 > out/\$1.client 2>&1
  sleep 1; [ -e /dev/rmtest ] && echo alive >> out/\$1.client
  slay -f \$(basename \$2) > /dev/null 2>&1; sleep 1
}
serve rmsan-normal ringdev.rmsan normal
serve rmsan-short ringdev.rmsan short
serve asan-short ringdev.asan short
serve fixed-short fixed/ringdev.rmsan short
serve fixed-normal fixed/ringdev.rmsan normal
export RMSAN_LOG=out/rmsan-log.file; serve rmsan-log ringdev.rmsan short; unset RMSAN_LOG
true"
scp -q -r "$HOST:$REMOTE/out" "$TMP/"
O=$TMP/out

fails=0
check() { # <description> <command...>: passes if the command succeeds
  local what=$1; shift
  if "$@" > /dev/null 2>&1; then echo "ok    $what"; else echo "FAIL  $what"; fails=$((fails + 1)); fi
}
quiet() { ! grep -q -E 'ERROR: AddressSanitizer|^rmsan' "$1"; }
has_all() { local p; while IFS= read -r p; do grep -q -E "$p" "$2" || return 1; done < <(echo "$1" | tr ';' '\n'); }
for n in 1 2 3 4 5 6 7 7-short; do
  check "bug $n is reported by the fuzz build" has_all "${WANT[$n]}" "$O/buggy-bugs-$n"
  check "bug $n: the corrected driver is clean" eval "quiet $O/fixed-bugs-$n && grep -q rc=0 $O/fixed-bugs-$n"
done
for f in "$O"/buggy-seeds-* "$O"/fixed-seeds-* "$O"/halt-seeds-*; do
  check "no report for $(basename "$f")" eval "quiet $f && grep -q rc=0 $f"
done
check "bug 4 does not crash a build without rmsan" grep -q rc=0 "$O/plain-4"
check "standalone: ordinary use raises nothing" eval "[ ! -s $O/rmsan-normal.server ] && grep -q alive $O/rmsan-normal.client"
check "standalone: ordinary use works" eval "! grep -q -E ' -1 |Invalid|Bad' $O/rmsan-normal.client && grep -q 'length 5' $O/rmsan-normal.client"
check "standalone: a short message is reported by rmsan" grep -q '^rmsan: read of 4 byte' "$O/rmsan-short.server"
check "standalone: with RMSAN_LOG the report is in that file, not on stderr" eval "grep -q '^rmsan: read of 4 byte' $O/rmsan-log.file && grep -q use-after-poison $O/rmsan-log.file && [ ! -s $O/rmsan-log.server ]"
check "standalone: ASan alone says nothing about it" eval "[ ! -s $O/asan-short.server ] && grep -q alive $O/asan-short.client"
check "standalone: the corrected driver refuses it" eval "[ ! -s $O/fixed-short.server ] && grep -q 'Invalid argument' $O/fixed-short.client"
check "standalone: the corrected driver, ordinary use" eval "[ ! -s $O/fixed-normal.server ] && grep -q alive $O/fixed-normal.client"

if [ "$fails" -gt 0 ]; then
  echo "$fails check(s) failed; outputs kept in $O"; trap - EXIT; exit 1
fi
echo "all checks passed"
