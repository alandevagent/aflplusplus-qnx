# AFL++ for QNX

[AFL++](https://github.com/AFLplusplus/AFLplusplus) is a coverage-guided fuzzer. This folder
builds it for **QNX SDP 8.0** with the SDK's `qcc`, for `x86_64` and `aarch64le`, in the layout
of [qnx-ports/build-files](https://github.com/qnx-ports/build-files).

A build makes two things for each CPU:

- **for the QNX target:** `afl-fuzz`, `afl-showmap`, `afl-tmin`, `afl-cmin`, `afl-analyze` and
  `afl-gotcpu`;
- **for the build host:** `afl-qcc` and `afl-q++`, which compile and instrument a program with
  QNX's `qcc`/`q++`, with AFL++'s GCC plugins and the runtime that is linked into the program.

Verified: AFL++ **v5.03c** (commit `dbaf11913c1b2702dee5b4d3dcfffd52f1defe50`) with the QNX
patches below, QNX SDP 8.0.0, gcc 12.2.0 (`gcc_ntox86_64`, `gcc_ntoaarch64le`), Ubuntu 24.04
host (WSL). The x86_64 build was run on a QNX 8.0 target in QEMU, where AFL++'s own checks give
18 passed, 0 failed, 2 skipped; see [`../../docs/test-results.md`](../../docs/test-results.md).
The aarch64le build was compiled and linked but not run.

## AFL++ needs six small patches for QNX

AFL++ v5.03c does not build for QNX as it is. The patches are in
[`../../patches`](../../patches) and are explained in the top-level README. They are being
proposed to AFL++; until they are merged, apply them to the source tree as shown below.

## Build

QNX ports build on a Linux host. You need the QNX SDP 8.0 SDK, `git`, `make`, `gcc` and `g++`.

```bash
mkdir -p ~/qnx_workspace && cd ~/qnx_workspace
git clone https://github.com/alandevagent/aflplusplus-qnx.git build-files
git clone --branch v5.03c https://github.com/AFLplusplus/AFLplusplus.git
for p in build-files/patches/*.patch; do git -C AFLplusplus apply "$PWD/$p"; done

source ~/qnx800/qnxsdp-env.sh

# The target's tools into a staging folder:
make -C build-files/ports/AFLplusplus \
    INSTALL_ROOT_nto=$PWD/stage USE_INSTALL_ROOT=true install -j$(nproc)

# Or into the SDK ($QNX_TARGET):
make -C build-files/ports/AFLplusplus install -j$(nproc)
```

What `install` writes:

| Path | What |
|---|---|
| `<INSTALL_ROOT>/<cpu>/usr/local/bin/afl-fuzz`, `afl-showmap`, `afl-tmin`, `afl-cmin`, `afl-analyze`, `afl-gotcpu` | the fuzzer and its tools, for the target |
| `nto-<cpu>/host/bin/afl-qcc`, `afl-q++` | the compiler wrapper, for the build host |
| `nto-<cpu>/host/lib/afl/` | GCC plugins, `afl-compiler-rt.o`, `libAFLDriver.a` |

The host side is specific to one CPU, so by default it stays in that CPU's folder. Put it
somewhere else with `HOST_INSTALL_ROOT=<dir>`; `bin/` and `lib/afl/` must stay next to each
other, because the wrapper finds its plugins and runtime relative to itself.

To build for one CPU only, run make in its folder, e.g.
`make -C build-files/ports/AFLplusplus/nto-x86_64-o install`.

## Use it

```bash
AFL=build-files/ports/AFLplusplus/nto-x86_64-o/host/bin

# A program that reads its input from stdin or a file:
$AFL/afl-qcc -O1 -g prog.c -o prog

# A libFuzzer-style harness (LLVMFuzzerTestOneInput), as used by OSS-Fuzz:
$AFL/afl-qcc -O1 -g -fsanitize=fuzzer harness.c lib.c -o fuzz_lib

TARGET=root@<target-ip>
ssh $TARGET mkdir -p /tmp/afl/in
scp stage/x86_64/usr/local/bin/afl-* prog $TARGET:/tmp/afl/
ssh $TARGET 'cd /tmp/afl && echo hello > in/seed &&
    AFL_NO_UI=1 AFL_SKIP_CPUFREQ=1 ./afl-fuzz -i in -o out -V 600 -- ./prog'
```

Crashing inputs are then in `/tmp/afl/out/default/crashes/` on the target.

## Run the tests on a target

AFL++'s own checks (`test/test-basic.sh`, `test/test-gcc-plugin.sh`) compile programs and run
the fuzzer in one place, which cannot work when the compiler is on the host and the fuzzer on
the target. [`../../tests/upstream-checks.sh`](../../tests/upstream-checks.sh) runs the same
checks split that way: it compiles on the host and runs on the target over ssh.

```bash
../../build.sh x86_64                      # the same build, into out/qnx-x86_64
../../tests/upstream-checks.sh x86_64 <ssh name of the target>
```

## Notes for QNX

- **Two copies of the source are built.** The host tools and the target tools write objects
  with the same names, so each is built in its own copy under `nto-<cpu>/build/`.
- **The GCC plugins are host programs.** They are built with the host's `g++` against the
  plugin headers that ship with QNX's gcc 12.2, and loaded by `qcc` when it compiles.
- **Shared memory.** QNX has no SysV shared memory; the build uses AFL++'s `mmap`
  (`shm_open`) mode, for the fuzzer and for the runtime (`-DUSEMMAP=1`).
- **AddressSanitizer.** Build with `AFL_USE_ASAN=1`. On the target, copy
  `$QNX_TARGET/<cpu>/lib/libasan.so.8` next to the program (`LD_LIBRARY_PATH`) and start the
  fuzzer with `on -ad ./afl-fuzz -m none -t 2000 ...`. The top-level README has the details.
- **Python is not used** (`NO_PYTHON=1`): AFL++'s Python mutator support would need Python
  for QNX at build time.
