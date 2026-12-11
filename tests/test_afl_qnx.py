#!/usr/bin/env python3
"""Unit tests for afl-qnx's text parsing and formatting, the parts that need no target.

These cover how afl-qnx turns a sanitizer report, a replay exit status and `pidin` output
into the findings and process table the report is built from. They run anywhere Python does:

    python3 tests/test_afl_qnx.py      # no pytest needed
    pytest tests/test_afl_qnx.py

The parts that talk to a QNX target over SSH are exercised by resmgr/test.sh and the target
campaigns, not here.
"""

import importlib.util
import sys
from importlib.machinery import SourceFileLoader
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
_loader = SourceFileLoader("aflqnx", str(ROOT / "afl-qnx"))
_spec = importlib.util.spec_from_loader("aflqnx", _loader)
afl = importlib.util.module_from_spec(_spec)
_loader.exec_module(afl)


def eq(got, want):
    if got != want:
        raise AssertionError(f"got {got!r}, want {want!r}")


def ok(cond, why=""):
    if not cond:
        raise AssertionError(why or "expected a true value")


# A sanitizer report whose only binary name is `binary.name` drives addr2line; frames that
# name another object (libc here) leave the offset list empty, so read_report does no
# symbolising and these tests need no SDK. The kind/detail parsing is what is checked.
def report(binary="fuzz_x", text=""):
    return afl.read_report(None, Path(binary), text)


def test_plural():
    eq(afl.plural(1, "finding"), "1 finding")
    eq(afl.plural(0, "finding"), "0 findings")
    eq(afl.plural(3, "byte"), "3 bytes")


def test_title_with_and_without_frames():
    eq(afl.title({"kind": "hang", "frames": []}), "hang")
    f = {
        "kind": "heap-buffer-overflow, write",
        "frames": [{"function": "parse", "file": "/a/b/records.c", "line": 29}],
    }
    eq(afl.title(f), "heap-buffer-overflow, write in parse (records.c:29)")


def test_resolve_target_known_and_unknown():
    ok("ringdev" in afl.target_names(), "ringdev is a shipped target")
    eq(afl.resolve_target("targets/ringdev/"), "ringdev")
    try:
        afl.resolve_target("no-such-target")
    except afl.Problem as e:
        ok("no target" in str(e))
    else:
        raise AssertionError("expected Problem for an unknown target")


def test_read_report_overflow_kind_and_access():
    text = (
        "==1==ERROR: AddressSanitizer: heap-buffer-overflow on address 0x1\n"
        "WRITE of size 4 at 0x1 thread T0\n"
        "    #0 0x5 (/proc/boot/libc.so.6+0x1a)\n"
        "SUMMARY: AddressSanitizer: heap-buffer-overflow (/proc/boot/libc.so.6+0x1a)\n"
        "exit status 1\n"
    )
    seen = report(text=text)
    eq(seen["kind"], "heap-buffer-overflow, write")
    eq(seen["detail"], "WRITE of size 4")
    eq(seen["frames"], [])  # no frame is in fuzz_x


def test_read_report_rmsan_line():
    text = (
        "rmsan: read of 16 byte(s) at offset 16 of a message of "
        "which the client sent only 24 byte(s)\n"
        "==1==ERROR: AddressSanitizer: use-after-poison on address 0x1\n"
        "READ of size 16 at 0x1 thread T1\n"
        "    #0 0x5 (/proc/boot/libc.so.6+0x1a)\n"
    )
    seen = report(text=text)
    eq(seen["kind"], "read past the received message (rmsan)")
    ok("offset 16" in seen["detail"])


def test_read_report_assertion_without_sanitizer():
    text = "In function foo -- src/bar.c:42 x < n -- assertion failed\nexit status 6\n"
    seen = report(text=text)
    eq(seen["kind"], "assertion failed")
    eq(seen["detail"], "x < n")
    eq(seen["frames"], [{"function": "foo", "file": "src/bar.c", "line": 42}])


def test_read_report_allocation_too_large():
    text = "==1==ERROR: AddressSanitizer failed to allocate 0x100000000 (4294967296) bytes\n"
    seen = report(text=text)
    eq(seen["kind"], "allocation too large to map")
    ok("4,294,967,296" in seen["detail"])


def test_classify_clean_hang_and_bare_crash():
    eq(afl.classify(None, Path("fuzz_x"), "ran fine\nexit status 0\n"), None)
    hang = afl.classify(None, Path("fuzz_x"), f"exit status {afl.REPLAY_TIMEOUT_STATUS}\n")
    eq(hang["kind"], f"no answer within {afl.REPLAY_SECONDS} s (hang)")
    crash = afl.classify(None, Path("fuzz_x"), "killed\nexit status 139\n")
    eq(crash["kind"], "crash without a sanitizer report")
    eq(crash["detail"], "exit status 139")


class _FakeTarget:
    """Stands in for the SSH target: returns canned `pidin` output for one query."""

    def __init__(self, text):
        self.text = text

    def sh(self, script, check=True, timeout=None):
        return self.text


def test_fuzzed_processes_parses_family_and_times():
    # `pidin family` (pid ... parent-pid in field 5 ... ./name) then the times block.
    family = "100  1  2  0  1 ./fuzz_x\n200  1  2  0  100 ./fuzz_x\n"
    times = "----\n100 fuzz_x RUNNING 5 1\n200 fuzz_x STOPPED 7 7\n"
    procs = afl.fuzzed_processes(_FakeTarget(family + times), "fuzz_x")
    eq(set(procs), {100, 200})
    eq(procs[100][0], 1)  # parent pid, field 5
    eq(procs[200][0], 100)
    ok("STOPPED" in procs[200][1])  # the state word was collected
    eq(procs[100][2], "5/1")  # cpu-time columns joined
    eq(procs[200][2], "7/7")


def _run_all():
    failed = 0
    for name, fn in sorted(globals().items()):
        if name.startswith("test_") and callable(fn):
            try:
                fn()
                print(f"ok   {name}")
            except Exception as e:
                failed += 1
                print(f"FAIL {name}: {e}")
    return failed


if __name__ == "__main__":
    sys.exit(1 if _run_all() else 0)
