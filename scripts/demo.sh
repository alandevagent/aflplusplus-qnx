#!/usr/bin/env bash
# The demo, the same every run: each step prints the command, then runs it.
#
#   scripts/demo.sh [ssh-host]        (default qnxvm; needs ./afl-qnx build to have run)
#
# DEMO_PAUSE=<seconds> waits after each step (default 2), for recording.
set -u
HOST=${1:-qnxvm}
cd "$(dirname "$0")/.."
T=out/qnx-x86_64/targets
if [ -z "${QNX_HOST:-}" ]; then  # the driver build below needs the SDK, as afl-qnx finds it
  source "${QNX_SDP:-$HOME/qnx800}/qnxsdp-env.sh" > /dev/null || { echo "QNX SDP not found: set QNX_SDP"; exit 1; }
fi
step() { printf '\n\033[1m# %s\033[0m\n' "$1"; }
show() { printf '\033[36m$ %s\033[0m\n' "$*"; "$@"; echo "(exit status $?)"; sleep "${DEMO_PAUSE:-2}"; }

step "The target is QNX"
show ssh -n "$HOST" uname -a

step "1. A library: one command from source to the line of the bug"
show ./afl-qnx fuzz records --time 60 --host "$HOST"

step "2. A driver (resource manager) that reads more of a message than the client sent"
echo "   Nothing crashes: the read stays inside the driver's own buffer."
targets/ringdev/build.sh x86_64 > /dev/null
CLIENT=(--push "$T/ringdev/ringclient" --wait-for /dev/ringdemo --client "./ringclient /dev/ringdemo short" --host "$HOST")
echo "   With AddressSanitizer alone:"
show ./afl-qnx resmgr-check "$T/ringdev/ringdev.asan" "${CLIENT[@]}" -- /dev/ringdemo
echo "   With rmsan linked in (no change to the driver's source):"
show ./afl-qnx resmgr-check "$T/ringdev/ringdev.rmsan" "${CLIENT[@]}" -- /dev/ringdemo

step "3. The fuzzer finds it by itself, and says who can reach it"
show ./afl-qnx fuzz ringdev --time 120 --fresh --host "$HOST"

step "4. In CI: a JUnit file and a failing exit status"
show head -12 out/qnx-x86_64/report/ringdev/junit.xml
echo "report: out/qnx-x86_64/report/ringdev/index.html"
