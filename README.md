# AFL++ for QNX 8.0

Fuzz C/C++ code and **QNX resource managers** on a QNX 8.0 target with
[AFL++](https://github.com/AFLplusplus/AFLplusplus), a widely used open-source fuzzer, and
AddressSanitizer. Programs are compiled and instrumented on the host with QNX's own `qcc`;
the fuzzer runs on the target, so the code is tested with QNX's libc, kernel and message
passing.

```sh
git clone https://github.com/alandevagent/aflplusplus-qnx && cd aflplusplus-qnx
./afl-qnx vm start          # a QNX 8.0 QEMU machine (or name your own with --host)
./afl-qnx build             # AFL++ for QNX, once
./afl-qnx fuzz ringdev      # build, fuzz on QNX for 5 minutes, group, minimise, report
```

```text
target   ringdev (ASan + rmsan) on qnxvm, QNX 8.0.0
fuzzed   302 s, corpus of 147 inputs
found    5 distinct findings in 27 saved inputs
   1. read past the received message (rmsan) in io_devctl (ringdev.c:146)
      reachable without root: yes
      out/qnx-x86_64/report/ringdev/reproducers/01-read-past-the-received-message-rmsan.bin (3 bytes)
   2. read past the received message (rmsan) in io_devctl (ringdev.c:169)
      reachable without root: yes
   3. heap-buffer-overflow, read in io_devctl (ringdev.c:169)
      reachable without root: yes
   4. heap-use-after-free, read in wake_waiters (ringdev.c:63)
      reachable without root: yes
   5. negative-size-param in on_expire (ringdev.c:235)
      reachable without root: no
report   out/qnx-x86_64/report/ringdev/index.html
```

That is a real run (`--fresh`: 5 minutes from the ten seeds in the repository, not from a kept corpus) on the example driver
in this repository, which has seven bugs planted on purpose; one reproducer path is shown
here, the run prints one per finding. Fuzzing is random, so another run of the same length finds a different
subset of the seven bugs. The exit status is 1 when something was found, and the report
folder has an HTML page, a JUnit file for CI and a minimised reproducer per finding.

![What runs where](docs/architecture.svg)

## What it does

- **Fuzz C/C++ libraries** with libFuzzer-style harnesses (`LLVMFuzzerTestOneInput`), as used
  by OSS-Fuzz: they build unchanged with `afl-qcc -fsanitize=fuzzer`.
- **Fuzz resource managers**, QNX's drivers and services, through real `open`/`read`/
  `write`/`devctl` messages, pulses, `ionotify` and messages whose header claims more than
  was sent, with coverage of their handlers ([`resmgr/`](resmgr)).
- **rmsan**, a check for a bug class of resource managers that neither a crash signal nor
  plain ASan shows: a handler that reads more of its message than the client sent. It works
  under the fuzzer and also **without one**: link it into an unchanged resource manager and
  run its ordinary clients and tests (`afl-qnx resmgr-check`).
- **Who can reach a finding.** Each finding in a resource manager is sent again from
  outside, to the driver started on its own, as root and as an ordinary user. The report
  says whether it is reachable without root.
- **One front-end**, [`afl-qnx`](afl-qnx) (Python 3, standard library only): it checks the
  setup and says what to fix, fuzzes, starts the fuzzer again if it stops early, replays
  every saved input with ASan, groups them into distinct findings (a kind of error at a source
  line: one bug can give more than one, such as an rmsan read and then an overflow), minimises
  a reproducer for each with `afl-tmin` on the target, and writes HTML, JUnit and JSON.

How resource managers break, and which tool finds each kind, is in
[docs/resmgr-bug-classes.md](docs/resmgr-bug-classes.md). A step-by-step codelab is in
[docs/codelab/](docs/codelab/fuzz-qnx-aflplusplus/fuzz-qnx-aflplusplus.md).

## Why on QNX, and why it matters

- On QNX, drivers are ordinary processes that take requests as messages. That is what makes
  this possible: a driver can be fuzzed with coverage and ASan like any program, and rmsan
  can compare what a handler reads with what the kernel delivered.
- QNX runs where a system must keep answering: cars, medical devices, industrial control.
  There a driver that stops answering a client, or acts on bytes it was never sent, is a
  fault even when nothing crashes. `afl-qnx` reports inputs after which a driver gives no
  answer, and rmsan reports reads of bytes the client never sent; both run on the target,
  with the real kernel, message passing and libraries.
- Regulated markets that QNX serves ask for fuzz testing. The FDA's guidance
  [Cybersecurity in Medical Devices](https://www.fda.gov/media/119933/download) (February
  2026, page 26) asks manufacturers for evidence of fuzz testing as part of vulnerability
  testing, which it describes with reference to ANSI/ISA 62443-4-1.
- Before this port, AFL++ had no QNX support (v5.03c's source does not mention QNX), and
  neither AFL++, libFuzzer nor honggfuzz lists QNX as a platform.

## What it found

All results are about code we fuzzed, on our QEMU target; none is about QNX itself.

| Target | Result |
|---|---|
| `examples/records` (a parser with a planted one-byte overflow) | `heap-buffer-overflow, write in records_parse (records.c:29)` in a 60-second run |
| `resmgr/example/ringdev` (a resource manager, 7 planted bugs) | the 5-minute run above: 5 distinct findings from 4 of the 7 bugs (3, 4, 5 and 6); bug 4 is reported only by rmsan. Four are reachable by a client without root. The pulse one (bug 5) is not reachable through an ordinary user's messages, because on our target that user's `MsgSendPulse()` to the driver failed with `EPERM`; with ringdev's expiry timer on, the timer's own pulse triggers it whenever fewer than 16 bytes are stored. Other runs also found bugs 1 and 7; none found bug 2. `resmgr/test.sh` checks all seven |
| `ringdev-fixed` (the same driver, corrected) | nothing in a 5-minute campaign |
| [`dev-can-linux`](https://github.com/Deniz-Eren/dev-can-linux) (a third-party CAN driver for QNX, GPL-2.0), its own test suite under rmsan | no report. rmsan checked 105 messages, and for 80 of them watched bytes the client had not sent. The test results match the build without rmsan: the baud tests pass, and the io and raw tests fail in both builds in our setup, with virtual devices and no CAN hardware (`targets/dev-can-linux/check.sh`) |
| [QNX's epoll service](https://github.com/qnx-ports/epoll) (Apache-2.0; a resource manager that runs as a thread in its client's process), built from its unmodified sources with rmsan linked in (`targets/epoll`) | fuzzed in a 10-minute campaign; any findings go to the maintainers |
| [COVESA dlt-daemon](https://github.com/COVESA/dlt-daemon) `master` | a read past the payload in `dlt_message_argument_print_v2()`; two-line fix merged upstream on 2026-12-14: [COVESA/dlt-daemon#935](https://github.com/COVESA/dlt-daemon/pull/935) ([`upstream/`](upstream)) |
| [Eclipse zenoh-pico](https://github.com/eclipse-zenoh/zenoh-pico) | at release tag 1.5.0, a 5-minute campaign found allocations whose size is taken from the input, in the locator decoder (upstream has since bounded that count: zenoh-pico #1237), and a failed bounds assertion when reading bytes. None of the three saved inputs shows anything on current `main`, and a 10-minute campaign on `main` found nothing |
| Open-source libraries that QNX has ported (`targets/`) | fuzzed; any findings go to the maintainers |

`resmgr/test.sh` checks on the target that each planted bug in `ringdev` is reported, bug 4
only by rmsan, and that the corrected driver and an ordinary client raise nothing.

## Where the QNX-specific parts are

- [`resmgr/rmfuzz.c`](resmgr/rmfuzz.c): runs a resource manager inside the fuzzed process and
  drives it through the kernel's message passing: `_RESMGR_FLAG_SELF`, raw `MsgSendv` with
  claimed lengths, `_IO_MSG`, `ionotify`, pulses for every code the driver registered with
  `pulse_attach()`, a 10 ms `TimerTimeout` on every call so parked clients and unblock
  handlers run, a dispatch thread that lives only during an input, and a replay mode that
  sends an input from outside as any user.
- [`resmgr/rmsan.c`](resmgr/rmsan.c): poisons the receive buffer past `ctp->info.msglen`
  for ASan while a handler runs; follows `MsgRead*`, `resmgr_msgread*`, `resmgr_msgget*` and
  `resmgr_msg_again()`; linked in with `--wrap`, so no source change.
- [`patches/`](patches): what AFL++ needed for QNX, each explained [below](#what-the-patches-change).
- [`afl-qnx`](afl-qnx): ASan on QNX (`on -ad`, the SDK's `libasan` copied over, no core dumps
  of 1.8 GB ASan processes), frames symbolised with the SDK's `addr2line`, `on -u` for the
  unprivileged replay.
- [`ports/AFLplusplus`](ports/AFLplusplus): build files in the layout of
  [qnx-ports/build-files](https://github.com/qnx-ports/build-files), for both CPUs.
- [`tests/upstream-checks.sh`](tests/upstream-checks.sh): AFL++'s own checks, compiled on the
  host and run on the target.
- [`tests/test_afl_qnx.py`](tests/test_afl_qnx.py): host unit tests for the `afl-qnx`
  front-end's parsing and formatting (sanitizer reports, replay exit statuses, `pidin`
  output) — no target needed: `python3 tests/test_afl_qnx.py`.

## Status

| | x86_64 | aarch64le |
|---|---|---|
| Builds (fuzzer, tools, GCC plugin, runtime) | yes | yes |
| Runs on a QNX 8.0 target | yes, QEMU | not tested (no aarch64 target) |
| AFL++'s own checks on the target | 18 passed, 0 failed, 2 skipped | — |

Tested on QNX SDP 8.0 (QNX 8.0.0 target image for QEMU x86_64, made with `mkqnximage`, 4 CPUs,
8 GB), toolchain `qcc` with GCC 12.2.0 (`gcc_ntox86_64`), built on Ubuntu 24.04 (WSL 2).
Check results: [docs/test-results.md](docs/test-results.md). The host-side checks (the
front-end's unit tests, script syntax, patch format) also run in GitHub Actions on every push;
what needs `qcc` or a target runs locally, because the SDK cannot be redistributed.

Upstream: the dlt-daemon fix is merged
([COVESA/dlt-daemon#935](https://github.com/COVESA/dlt-daemon/pull/935)), and so is a fix the port
exposed in AFL++ ([AFLplusplus#2966](https://github.com/AFLplusplus/AFLplusplus/pull/2966)); the QNX support is in review
at AFL++ as [AFLplusplus#2967](https://github.com/AFLplusplus/AFLplusplus/pull/2967); the build files are prepared as a draft for qnx-ports
([`upstream/`](upstream)).

## Use it

You need QNX SDP 8.0, `git`, `make`, `gcc`, `g++` and Python 3 on a Linux host (or WSL 2),
and a QNX 8.0 target you reach over ssh as root, with **6 GB of RAM or more** for ASan.

| Command | What it does |
|---|---|
| `./afl-qnx vm start\|stop\|status` | a QNX 8.0 QEMU machine to fuzz on, made with the SDK's `mkqnximage` |
| `./afl-qnx build` | AFL++ for QNX, into `out/qnx-x86_64/` |
| `./afl-qnx fuzz` | list the targets |
| `./afl-qnx fuzz <target> [--time S] [--plain]` | build, fuzz, group, minimise, report; exit 1 on findings |
| `./afl-qnx report <target>` | write the last run's report again |
| `./afl-qnx replay <target> <file>...` | run saved inputs through a target's ASan build: is it fixed? |
| `./afl-qnx resmgr-link --cflags\|--libs` | flags that link rmsan into a resource manager, no source change |
| `./afl-qnx resmgr-check <program> --client CMD ... [-- args]` | run it on the target while its clients use it; what rmsan and ASan saw |

A target is a folder in [`targets/`](targets) with a `build.sh`; `./afl-qnx fuzz` lists them.
The ones here: `records`, `ringdev`, `ringdev-fixed`, `epoll`, dlt-daemon, CANdb, zenoh-pico and
cJSON as QNX ported them, dlt-daemon and zenoh-pico from their upstream sources, and
`dev-can-linux` (built and run with its own tests, not fuzzed). A new one is a harness and
a few lines of shell; see [`targets/records/build.sh`](targets/records/build.sh).

### By hand

`afl-qnx build` runs `./build.sh x86_64` (or `aarch64le`), which fetches AFL++ v5.03c at a
pinned commit, applies [`patches/`](patches) and builds:

- `out/qnx-<cpu>/host/bin/afl-qcc`, `afl-q++`: use them like `qcc`/`q++`. They add AFL++'s
  GCC plugin and link its runtime; `-fsanitize=fuzzer` links AFL++'s libFuzzer driver.
- `out/qnx-<cpu>/target/bin/`: `afl-fuzz`, `afl-showmap`, `afl-tmin`, `afl-cmin`,
  `afl-analyze`, `afl-gotcpu`, to copy to the target.

```sh
AFL_USE_ASAN=1 out/qnx-x86_64/host/bin/afl-qcc -O1 -g -fsanitize=fuzzer harness.c lib.c -o fuzz_lib
scp out/qnx-x86_64/target/bin/afl-fuzz fuzz_lib qnxvm:/tmp/afl/
scp $QNX_TARGET/x86_64/lib/libasan.so.8 qnxvm:/tmp/afl/lib/   # the target image lacks it
ssh qnxvm 'cd /tmp/afl && LD_LIBRARY_PATH=/tmp/afl/lib AFL_NO_UI=1 AFL_SKIP_CPUFREQ=1 \
  on -ad ./afl-fuzz -m none -t 2000 -i in -o out -- ./fuzz_lib'
```

- `on -ad` starts the fuzzer with address-space randomisation off, which ASan on QNX needs.
- `-t 2000` gives each input 2 seconds: the fork server sometimes has to retry `fork()` for
  an ASan build (patch 6). For long ASan runs by hand, see what patch 6 says about stopped
  processes that stay behind.
- In our setup each ASan process takes about 1.8 GB on start, and the fuzzer keeps two alive; with 4 GB
  our campaigns ran out of memory after a while.

## What the patches change

AFL++ [v5.03c](https://github.com/AFLplusplus/AFLplusplus/tree/v5.03c)
(commit `dbaf11913c1b2702dee5b4d3dcfffd52f1defe50`), seven small patches; this repository is
not a fork.

1. **Build** (`GNUmakefile`): `make SYS=QNX` cross-compiles the fuzzer with `qcc`. QNX has no
   SysV shared memory, so AFL++ uses its mmap (`shm_open`) mode; sockets come from `libsocket`.
2. **Portability** (`afl-performance.c`, `afl-fuzz-init.c`, `afl-cmin.c`,
   `afl-compiler-rt.o.c`): QNX has no `<endian.h>`, no `d_type` in `struct dirent` and no
   `syscall()`; each spot falls back to code AFL++ already has for other systems.
3. **Compiler wrapper** (`afl-cc.c`): `afl-cc` runs on the build host, so its `#ifdef`s describe
   the host. It now recognises QNX's compilers (`qcc`, `q++`, `nto*-gcc`) and leaves out `-ldl`
   (QNX has `dlsym` in libc).
4. **A bug the port exposed** (`afl-tmin.c`, `afl-analyze.c`): `afl-tmin`'s exit handler called
   `unlink(NULL)`, which is undefined behaviour. It faulted on our QNX target: `afl-tmin`
   ended with SIGSEGV after every successful run. `afl-analyze` has the same call on a rarer
   path (an exit before its file name is set), which we did not observe; both get a check.
5. **Sanitizers** (`afl-cc.c`): `qcc` compiles `-fsanitize=address`/`undefined` but does not
   link the runtimes, so `afl-cc` adds `-lasan`/`-lubsan` for QNX when `AFL_USE_ASAN` or
   `AFL_USE_UBSAN` is set, or when `-fsanitize=` names ASan, UBSan or a single UBSan check
   such as `signed-integer-overflow` (the last case added after review of the upstream pull
   request).
6. **Fork server** (`afl-compiler-rt.o.c`): in our setup (ASan builds on a QEMU target) the
   fork server's `fork()` sometimes returned an error, and the session stopped with "Unable
   to request new process from fork server (OOM?)". It now retries for up to a second.

   What we measured since: in persistent mode (many inputs per process, the process stopped
   between inputs), a fuzzed process sometimes stayed behind after afl-fuzz recorded a
   timeout. Under ASan each holds about 1.8 GB, so after two or three of them `fork()` had
   too little memory. With one input per process (`AFL_FUZZER_LOOPCOUNT=1`) none stayed
   behind, but far fewer inputs ran. So `afl-qnx` keeps persistent mode and its watchdog
   ends a child of the fork server that stays stopped without using CPU (`--one-input`
   selects one input per process). The stop still happens now and then (3 times in a 10-minute zenoh-pico
   run); `afl-qnx` resumes the session each time, with the corpus kept. Why the stopped
   process is left behind is not established.

The GCC plugin itself needs no change: it is built with the host's `g++` against the plugin
headers that ship with QNX's GCC 12.2.

## Run AFL++'s own checks on your target

```sh
tests/upstream-checks.sh x86_64 qnxvm      # qnxvm: an ssh host alias for the target
```

This compiles AFL++'s test programs on the host and runs the checks from its
`test/test-basic.sh` and `test/test-gcc-plugin.sh` on the target, with the same wording.

## Fuzz responsibly

Fuzz your own code and open-source code. Findings in someone else's code go to its
maintainers first, without crashing inputs, until it is fixed.

## Licence

AGPL-3.0-or-later, the same as AFL++ itself (see [LICENSE](LICENSE)); this covers everything in
this repository, including rmsan and rmfuzz. The AFL++ runtime that is linked into the programs
you fuzz is Apache-2.0 upstream. rmsan and rmfuzz are linked only into the test builds you
fuzz or check, not into the driver you ship.
