# AFLplusplus: build files for QNX 8.0 (draft)

Adds `ports/AFLplusplus`: build files for [AFL++](https://github.com/AFLplusplus/AFLplusplus),
a coverage-guided fuzzer, on QNX SDP 8.0 (`x86_64`, `aarch64le`).

**Draft, because AFL++ needs source changes for QNX that are not merged yet.** They are
proposed in AFLplusplus/AFLplusplus#B_NUMBER (and #A_NUMBER, a small fix it depends on). Until
those are merged the README has the user apply the patches from https://github.com/alandevagent/aflplusplus-qnx. When they are
merged I will change the README to build a plain upstream checkout and mark this ready.

## What it builds

- For the target: `afl-fuzz`, `afl-showmap`, `afl-tmin`, `afl-cmin`, `afl-analyze`,
  `afl-gotcpu`, installed under `<INSTALL_ROOT>/<cpu>/usr/local/bin`.
- For the build host: `afl-qcc` and `afl-q++` (AFL++'s compiler wrapper with QNX's `qcc`/`q++`,
  its GCC plugins and the runtime linked into fuzzed programs). These are host programs, so
  they are not installed into `$QNX_TARGET`; by default they stay in `nto-<cpu>/host/`
  (`HOST_INSTALL_ROOT` moves them). Tell me if you prefer another place for host tools.

## How it was tested

- `make -C ports/AFLplusplus install INSTALL_ROOT_nto=... USE_INSTALL_ROOT=true` on Ubuntu
  24.04 with QNX SDP 8.0.0 (gcc 12.2.0): both CPUs build; `afl-qcc` from each `host/`
  compiles a program for its CPU.
- x86_64, on a QNX 8.0 target in QEMU: AFL++'s own checks, split into a host and a target
  half by `tests/upstream-checks.sh` in https://github.com/alandevagent/aflplusplus-qnx, give 18 passed, 0 failed, 2 skipped.
- aarch64le was compiled and linked, not run.
- Not tested: the Docker build environment.

🤖 Generated with [Claude Code](https://claude.com/claude-code)
