# AFL++ for QNX 8.0

Coverage-guided fuzzing on a QNX 8.0 target with [AFL++](https://github.com/AFLplusplus/AFLplusplus),
a widely used open-source fuzzer. Programs are compiled and instrumented on the host with QNX's
own `qcc`; `afl-fuzz` runs on the QNX target.

This repository is not a fork. It holds six small patches against AFL++
[v5.03c](https://github.com/AFLplusplus/AFLplusplus/tree/v5.03c)
(commit `dbaf11913c1b2702dee5b4d3dcfffd52f1defe50`) and a script that fetches that exact commit,
applies them and builds everything.

## Status

| | x86_64 | aarch64le |
|---|---|---|
| Builds (fuzzer, tools, GCC plugin, runtime) | yes | yes |
| Runs on a QNX 8.0 target | yes, QEMU | not tested yet |
| AFL++'s own checks on the target | 18 passed, 0 failed, 2 skipped | — |

Tested on QNX SDP 8.0 (QNX 8.0.0 target image for QEMU x86_64, made with `mkqnximage`),
toolchain `qcc` with GCC 12.2.0 (`gcc_ntox86_64`), built on Ubuntu 24.04 (WSL).
The check results are in [docs/test-results.md](docs/test-results.md).

## Build

You need QNX SDP 8.0, `git`, `make`, `gcc` and `g++` on a Linux host.

```sh
source ~/qnx800/qnxsdp-env.sh
./build.sh x86_64          # or: ./build.sh aarch64le
```

Everything lands in `out/qnx-<variant>/`:

- `host/bin/afl-qcc`, `host/bin/afl-q++`: use them like `qcc`/`q++`. They add AFL++'s GCC
  plugin and link its runtime. `-fsanitize=fuzzer` links AFL++'s libFuzzer driver, so existing
  `LLVMFuzzerTestOneInput` harnesses (as in OSS-Fuzz) build unchanged.
- `target/bin/`: `afl-fuzz`, `afl-showmap`, `afl-tmin`, `afl-cmin`, `afl-analyze`,
  `afl-gotcpu`. Copy them to the target.

## Fuzz something

```sh
out/qnx-x86_64/host/bin/afl-qcc -O1 -g examples/magic/magic.c -o magic
scp out/qnx-x86_64/target/bin/* magic qnxvm:/tmp/afl/
ssh qnxvm 'cd /tmp/afl && mkdir -p in && echo hello > in/seed &&
  AFL_NO_UI=1 AFL_SKIP_CPUFREQ=1 ./afl-fuzz -i in -o out -V 600 -- ./magic'
```

`examples/magic` crashes only on inputs that start with `QNX!`. Random inputs almost never hit
that, but AFL++'s coverage feedback finds it byte by byte. It can take several minutes (one of
our runs had not found it after two), so this example fuzzes for ten; the crash then waits in
`out/default/crashes/`. The codelab in `docs/codelab/` uses a library that finds its bug in
seconds.

### With AddressSanitizer

Most memory bugs do not crash on their own. Build with `AFL_USE_ASAN=1` and ASan turns each one
into a crash the fuzzer saves:

```sh
AFL_USE_ASAN=1 out/qnx-x86_64/host/bin/afl-qcc -O1 -g -fsanitize=fuzzer harness.c lib.c -o fuzz_lib
scp $QNX_TARGET/x86_64/lib/libasan.so.8 qnxvm:/tmp/afl/lib/   # the target image lacks it
ssh qnxvm 'cd /tmp/afl && LD_LIBRARY_PATH=/tmp/afl/lib AFL_NO_UI=1 AFL_SKIP_CPUFREQ=1 \
  on -ad ./afl-fuzz -m none -t 2000 -i in -o out -- ./fuzz_lib'
```

- `on -ad` starts the fuzzer with address-space randomisation off, which ASan on QNX needs.
- `-t 2000` gives each input 2 seconds. The fork server sometimes has to retry `fork()` for an
  ASan build (patch 6); with AFL++'s default timeout, afl-fuzz can give up first.
- Give the target at least 6 GB of RAM. Each ASan process takes about 1.8 GB on start, and
  the fuzzer keeps two alive (its fork server and the current child). With 4 GB our
  campaigns ran out of memory after a while.

## Fuzz a resource manager

Drivers and services on QNX are resource managers: processes that take `open`, `read`,
`write` and `devctl` requests as messages. [`resmgr/`](resmgr) holds `rmfuzz`, a harness that
runs your resource manager inside the fuzzed process and drives it with real messages, so the
fuzzer sees the coverage of its handlers and ASan checks them. It comes with `ringdev`, an
example resource manager with three bugs planted on purpose; the fuzzer finds the first within
seconds. See [resmgr/README.md](resmgr/README.md).

## Fuzz open-source libraries that QNX has ported

[`targets/`](targets) has harnesses and pinned build scripts for open-source libraries as
ported by [qnx-ports](https://github.com/qnx-ports): dlt-daemon, CANdb, zenoh-pico and cJSON.
Each builds an ASan and a plain fuzzer.

```sh
targets/zenoh-pico/build.sh x86_64
./run-target.sh zenoh-pico qnxvm 600 plain       # results in out/qnx-x86_64/results/
./triage.sh zenoh-pico qnxvm out/qnx-x86_64/results/zenoh-pico-plain/crashes asan
```

`triage.sh` replays each crash with the ASan build and groups them by kind and location, or,
for plain builds, reads the cores QNX's `dumper` writes with the SDK's `gdb`. Any findings
go to the maintainers of that code first; none are published here.

## What the patches change

1. **Build** (`GNUmakefile`): `make SYS=QNX` cross-compiles the fuzzer with `qcc`. QNX has no
   SysV shared memory, so AFL++ uses its mmap (`shm_open`) mode; sockets come from `libsocket`.
2. **Portability** (`afl-performance.c`, `afl-fuzz-init.c`, `afl-cmin.c`,
   `afl-compiler-rt.o.c`): QNX has no `<endian.h>`, no `d_type` in `struct dirent` and no
   `syscall()`; each spot falls back to code AFL++ already has for other systems.
3. **Compiler wrapper** (`afl-cc.c`): `afl-cc` runs on the build host, so its `#ifdef`s describe
   the host. It now recognises QNX's compilers (`qcc`, `q++`, `nto*-gcc`) and leaves out `-ldl`
   (QNX has `dlsym` in libc).
4. **A bug the port exposed** (`afl-tmin.c`, `afl-analyze.c`): their exit handlers could call
   `unlink(NULL)`, which is undefined behaviour. It faulted on our QNX target: `afl-tmin`
   ended with SIGSEGV after every successful run. The fix helps every platform.
5. **Sanitizers** (`afl-cc.c`): `qcc` compiles `-fsanitize=address`/`undefined` but does not
   link the runtimes, so `afl-cc` adds `-lasan`/`-lubsan` for QNX when `AFL_USE_ASAN` or
   `AFL_USE_UBSAN` is set.

6. **Fork server** (`afl-compiler-rt.o.c`): in our setup (ASan builds on a QEMU target) the
   fork server's `fork()` sometimes returned an error at the start of a session, and the fork
   server exited, stopping the session with "Unable to request new process from fork server
   (OOM?)". It now retries for up to a second. With the retry and `-t 2000` the stop became
   rare but did not go away, and its cause is not established: if a session stops this way
   in its first second, start it again (`qtk fuzz` does that itself).

The GCC plugin itself needs no change: it is built with the host's `g++` against the plugin
headers that ship with QNX's GCC 12.2.

## Run AFL++'s own checks on your target

```sh
tests/upstream-checks.sh x86_64 qnxvm      # qnxvm: an ssh host alias for the target
```

This compiles AFL++'s test programs on the host and runs the checks from its
`test/test-basic.sh` and `test/test-gcc-plugin.sh` on the target, with the same wording.

## Licence

AGPL-3.0-or-later, the same as AFL++ itself (see [LICENSE](LICENSE)). The AFL++ runtime that is
linked into the programs you fuzz is Apache-2.0 upstream, so your own code is not affected.
