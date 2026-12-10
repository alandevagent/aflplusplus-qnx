# Test results

AFL++'s own checks, run with `tests/upstream-checks.sh x86_64 qnxvm` on 2026-12-10.

- Target: QNX 8.0.0 x86_64, QEMU image made with `mkqnximage --type=qemu --arch=x86_64`
- Toolchain: QNX SDP 8.0, `qcc -Vgcc_ntox86_64` (GCC 12.2.0); host Ubuntu 24.04 (WSL), g++ 13.3
- AFL++ v5.03c (`dbaf11913c1b2702dee5b4d3dcfffd52f1defe50`) with `patches/` (0001-0006); last run
  after patch 0006, same result as with 0001-0004, and no core files left on the target

**18 passed, 0 failed, 2 skipped.**

```
PASS afl-qcc hardened mode is hardened (stack protector present)
PASS afl-qcc compilation succeeded
PASS afl-qcc instrumentation present and working correctly
PASS afl-qcc same input produces same coverage
PASS afl-qcc afl-showmap correctly produced different coverage for different input files
PASS afl-qcc afl-showmap correctly produced same coverage for same input files via -i
PASS afl-qcc run reported 5 instrumented locations which is fine
PASS afl-showmap exit code for normal execution is 0
PASS afl-showmap exit code for timeout is 1
PASS afl-showmap exit code for crash is 2
PASS afl-qcc hardened mode succeeded and is working
PASS afl-fuzz is working correctly with afl-qcc
PASS afl-cmin correctly minimized the number of testcases
SKIP afl-cmin.py (needs Python on the target)
SKIP afl-cmin.bash (needs bash on the target)
PASS afl-tmin correctly minimized the testcase
PASS gcc_plugin run reported 5 instrumented locations which is fine
PASS gcc_plugin instrumentlist feature works correctly
PASS gcc_plugin persistent mode feature works correctly
PASS gcc_plugin setjmp/returns_twice instrumentation works correctly
```

The two skipped checks need Python or bash, which the QNX QEMU image does not include. AFL++'s C
`afl-cmin` is tested instead. The checks are those of AFL++'s `test/test-basic.sh` and
`test/test-gcc-plugin.sh`, split so that compiling happens on the host and running on the
target (`tests/target-checks.sh`).
