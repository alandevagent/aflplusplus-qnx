#!/bin/sh
# Runs on the QNX target. The same checks, wording and environment as AFL++'s
# test/test-basic.sh and test/test-gcc-plugin.sh (v5.03c), for programs that
# tests/upstream-checks.sh cross-compiled on the host with afl-qcc.
# Prints one "PASS <check>", "FAIL <check>" or "SKIP <check>" line per check.
cd "$(dirname "$0")" || exit 1
PATH="$PWD/bin:$PATH"

# test/test-pre.sh defaults
export AFL_DISABLE_TRIM=1 AFL_EXIT_WHEN_DONE=1 AFL_EXIT_ON_TIME=60 AFL_SKIP_CPUFREQ=1
export AFL_I_DONT_CARE_ABOUT_MISSING_CRASHES=1 AFL_TRY_AFFINITY=1 AFL_NO_UI=1
MEM_LIMIT=none

pass() { echo "PASS $*"; }
fail() { echo "FAIL $*"; }
skip() { echo "SKIP $*"; }

test_compcov_binary_functionality() {
  RUN="afl-showmap -m ${MEM_LIMIT} -o /dev/null -- $1"
  $RUN 'LIBTOKENCAP' | grep 'your string was LIBTOKENCAP' \
    && $RUN 'BUGMENOT' | grep 'your string was BUGMENOT' \
    && $RUN 'BANANA' | grep 'your string started with BAN' \
    && $RUN 'APRI' | grep 'your string was APRI' \
    && $RUN 'kiWI' | grep 'your string was Kiwi' \
    && $RUN 'Avocado' | grep 'your string was avocado' \
    && $RUN 'GRAX' 3 | grep 'your string was a prefix of Grapes' \
    && $RUN 'LOCALVARIABLE' | grep 'local var memcmp works!' \
    && $RUN 'abc' | grep 'short local var memcmp works!' \
    && $RUN 'GLOBALVARIABLE' | grep 'global var memcmp works!'
} > /dev/null

C=afl-qcc
P=./test-instr.plain
rm -rf work && mkdir work && cd work || exit 1

# --- test-basic.sh ---------------------------------------------------------
test -x ../$P && pass "$C compilation succeeded" || fail "$C compilation succeeded"

echo 0 | AFL_QUIET=1 afl-showmap -m $MEM_LIMIT -o plain.0 -r -- ../$P > /dev/null 2>&1
AFL_QUIET=1 afl-showmap -m $MEM_LIMIT -o plain.1 -r -- ../$P < /dev/null > /dev/null 2>&1
if [ -e plain.0 ] && [ -e plain.1 ] && ! diff plain.0 plain.1 > /dev/null 2>&1; then
  pass "$C instrumentation present and working correctly"
else
  fail "$C instrumentation present and working correctly"
fi

echo 0 | AFL_QUIET=1 afl-showmap -m $MEM_LIMIT -o same0 -r -- ../$P > /dev/null 2>&1
echo 0 | AFL_QUIET=1 afl-showmap -m $MEM_LIMIT -o same1 -r -- ../$P > /dev/null 2>&1
if [ -e same0 ] && [ -e same1 ] && diff same0 same1 > /dev/null 2>&1; then
  pass "$C same input produces same coverage"
else
  fail "$C same input produces same coverage"
fi

mkdir -p i0 i1 o0 o1 is0 is1 os0 os1
echo 0 > i0/in; echo 1 > i1/in; echo 0 > is0/in; echo 0 > is1/in
for d in 0 1; do
  AFL_QUIET=1 afl-showmap -m $MEM_LIMIT -i i$d -o o$d -r -- ../$P -f @@ > /dev/null 2>&1
  AFL_QUIET=1 afl-showmap -m $MEM_LIMIT -i is$d -o os$d -r -- ../$P -f @@ > /dev/null 2>&1
done
if [ -e o0/in ] && [ -e o1/in ] && ! diff o0/in o1/in > /dev/null 2>&1; then
  pass "$C afl-showmap correctly produced different coverage for different input files"
else
  fail "$C afl-showmap correctly produced different coverage for different input files"
fi
if [ -e os0/in ] && [ -e os1/in ] && diff os0/in os1/in > /dev/null 2>&1; then
  pass "$C afl-showmap correctly produced same coverage for same input files via -i"
else
  fail "$C afl-showmap correctly produced same coverage for same input files via -i"
fi

TUPLES=$(echo 1 | AFL_QUIET=1 afl-showmap -m $MEM_LIMIT -o /dev/null -- ../$P 2>&1 | grep Captur | awk '{print $3}')
if [ "${TUPLES:-0}" -gt 1 ] && [ "${TUPLES:-0}" -lt 22 ]; then
  pass "$C run reported $TUPLES instrumented locations which is fine"
else
  fail "$C run reported ${TUPLES:-no} instrumented locations"
fi

E=../test-showmap-exit.plain
echo normal > exit-in
afl-showmap -m $MEM_LIMIT -t 1000 -q -o /dev/null -- $E exit-in > /dev/null 2>&1
rc=$?; [ $rc -eq 0 ] && pass "afl-showmap exit code for normal execution is 0" || fail "afl-showmap exit code for normal execution is 0 (got $rc)"
echo HANG > exit-in
afl-showmap -m $MEM_LIMIT -t 100 -q -o /dev/null -- $E exit-in > /dev/null 2>&1
rc=$?; [ $rc -eq 1 ] && pass "afl-showmap exit code for timeout is 1" || fail "afl-showmap exit code for timeout is 1 (got $rc)"
echo BOOM > exit-in
afl-showmap -m $MEM_LIMIT -t 1000 -q -o /dev/null -- $E exit-in > /dev/null 2>&1
rc=$?; [ $rc -eq 2 ] && pass "afl-showmap exit code for crash is 2" || fail "afl-showmap exit code for crash is 2 (got $rc)"

# The "is hardened" half (stack protector symbols) is checked with nm on the host.
if test_compcov_binary_functionality ../test-compcov.harden; then
  pass "$C hardened mode succeeded and is working"
else
  fail "$C hardened mode succeeded and is working"
fi

mkdir -p in && echo 0 > in/in
afl-fuzz -V07 -m $MEM_LIMIT -i in -o out -- ../$P > errors 2>&1
if ls out/default/queue/id:000002* > /dev/null 2>&1; then
  pass "afl-fuzz is working correctly with $C"
else
  fail "afl-fuzz is working correctly with $C"; sed 's/^/    /' errors | tail -20
fi

export AFL_QUIET=1
echo 000000000000000000000000 > in/in2
echo 111 > in/in3
rm -rf in2
afl-cmin -m $MEM_LIMIT -i in -o in2 -- ../$P > /dev/null 2>&1
CNT=$(ls in2/* 2> /dev/null | wc -l | tr -d ' ')
[ "$CNT" = 2 ] && pass "afl-cmin correctly minimized the number of testcases" \
  || fail "afl-cmin correctly minimized the number of testcases ($CNT)"
skip "afl-cmin.py (needs Python on the target)"
skip "afl-cmin.bash (needs bash on the target)"

rm -rf in2 && mkdir -p in2
afl-tmin -m $MEM_LIMIT -i in/in2 -o in2/in2 -- ../$P > /dev/null 2>&1
SIZE=$(wc -c < in2/in2 2> /dev/null | tr -d ' ')
[ "$SIZE" = 1 ] && pass "afl-tmin correctly minimized the testcase" \
  || fail "afl-tmin correctly minimized the testcase (to ${SIZE:-nothing})"
unset AFL_QUIET

# --- test-gcc-plugin.sh ----------------------------------------------------
TUPLES=$(echo 0 | AFL_QUIET=1 afl-showmap -m $MEM_LIMIT -o /dev/null -- ../$P 2>&1 | grep Captur | awk '{print $3}')
if [ "${TUPLES:-0}" -gt 1 ] && [ "${TUPLES:-0}" -lt 10 ]; then
  pass "gcc_plugin run reported $TUPLES instrumented locations which is fine"
else
  fail "gcc_plugin run reported ${TUPLES:-no} instrumented locations"
fi

if test_compcov_binary_functionality ../test-compcov.ilist \
  && echo 1 | AFL_QUIET=1 afl-showmap -m $MEM_LIMIT -o - -r -- ../test-compcov.ilist 2>&1 | grep -q "Captured 0 tuples"; then
  pass "gcc_plugin instrumentlist feature works correctly"
else
  fail "gcc_plugin instrumentlist feature works correctly"
fi

if echo foo | AFL_QUIET=1 afl-showmap -m $MEM_LIMIT -o /dev/null -q -r ../test-persistent; then
  pass "gcc_plugin persistent mode feature works correctly"
else
  fail "gcc_plugin persistent mode feature works correctly"
fi

if ../test-setjmp > /dev/null 2>&1; then
  TUPLES=$(AFL_QUIET=1 afl-showmap -m $MEM_LIMIT -o /dev/null -- ../test-setjmp 2>&1 | grep Captur | awk '{print $3}')
  [ "${TUPLES:-0}" -gt 0 ] && pass "gcc_plugin setjmp/returns_twice instrumentation works correctly" \
    || fail "gcc_plugin setjmp test has no instrumentation"
else
  fail "gcc_plugin setjmp test execution failed"
fi

cd .. && rm -rf work
