id: fuzz-qnx-aflplusplus
title: Fuzz C Code and Resource Managers on QNX 8.0 with AFL++ and AddressSanitizer
summary: Build AFL++ for QNX 8.0, fuzz a C library on a QNX target, use AddressSanitizer to turn silent memory errors into crashes with a source line, check a fix, and fuzz a QNX resource manager through real messages.
categories: Developer Tools
tags: intermediate
platforms: QNX 8.0 on QEMU (x86_64)
published: 2026-12-10
status: published
authors: alanahmet
feedback_link: https://github.com/qnx/codelabs/issues

# Fuzz C Code and Resource Managers on QNX 8.0 with AFL++ and AddressSanitizer

## Overview
Duration: 2:00

Code that parses input from outside (messages, files, network packets, `devctl` requests) is
where memory bugs hide, and unit tests only check the inputs someone thought of. A **fuzzer**
generates inputs by itself: it mutates a few example inputs, runs your code on each one, and
keeps the inputs that reach new code. It tries a very large
number of inputs, and saves every input that crashes the program.

[AFL++](https://github.com/AFLplusplus/AFLplusplus) is a widely used open-source fuzzer.
[aflplusplus-qnx](https://github.com/alanahmet/aflplusplus-qnx) builds it for QNX 8.0: you
compile on your host with QNX's own `qcc`, and the fuzzer runs **on the QNX target**, so your
code is tested with QNX's libc, kernel and message passing.

In this codelab you will:

- build AFL++ for QNX 8.0,
- write a fuzz harness for a small C library and fuzz it on a QNX target,
- add AddressSanitizer so a one-byte heap overflow becomes a crash with a source line,
- fix the bug and check the fuzzer no longer finds it,
- fuzz a QNX resource manager through real `open`, `write` and `devctl` messages,
- (optional) do all of it with one command, for CI.

### What you'll need

- A Linux host or WSL 2 on Windows (this codelab used Ubuntu 24.04 in WSL 2), with `git`,
  `make`, `gcc` and `g++`.
- **QNX SDP 8.0** installed (free for non-commercial use), giving you `qcc` and
  `ntox86_64-addr2line`.
- A **QNX 8.0 x86_64 target** you can reach with key-based SSH as `root`, with **at least
  6 GB of RAM**: on QNX each AddressSanitizer process takes about 1.8 GB, and the fuzzer keeps
  two of them alive. This codelab used a QEMU image built with `mkqnximage`, with 8 GB.

Positive
: Every command and output in this codelab comes from a real run on QNX 8.0 in QEMU. Your
numbers (crash counts, file names) will differ: fuzzing is random.

---

## Get a QNX target
Duration: 5:00

If you already have a QNX 8.0 x86_64 target with SSH access and 6 GB of RAM or more, skip to
the next step.

The SDK's `mkqnximage` builds a QEMU image. Build one with 4 CPUs, 8 GB of RAM and your SSH
key, start it in the background (`--run=-h`) and ask for its address:

```bash
source ~/qnx800/qnxsdp-env.sh
mkdir -p ~/qnx_vm && cd ~/qnx_vm
mkqnximage --type=qemu --arch=x86_64 --cpu=4 --ram=8G --ssh-ident=$HOME/.ssh/id_ed25519.pub \
  --hostname=qnxvm --data-size=512 --noprompt
mkqnximage --run=-h
mkqnximage --getip
```

Other QNX codelabs in this repository explain running QNX in QEMU in more detail.

This codelab calls the target `qnxvm`. Add an alias for it to `~/.ssh/config` (use your
target's address):

```text
Host qnxvm
    HostName 192.168.122.242
    User root
```

Check it answers and has the memory:

```bash
ssh qnxvm 'uname -a; pidin info | head -1'
```

```text
QNX qnxvm 8.0.0 2026/10/30-09:10:05EDT x86pc x86_64
CPU:X86_64 Release:8.0.0  FreeMem:7917MB/8191MB BootTime:Dec 10 07:42:20 UTC 2026
```

---

## Build AFL++ for QNX
Duration: 3:00

Clone the port and build it. `build.sh` fetches AFL++ v5.03c at a pinned commit, applies the
QNX patches and builds two sets of tools:

```bash
source ~/qnx800/qnxsdp-env.sh
git clone https://github.com/alanahmet/aflplusplus-qnx.git
cd aflplusplus-qnx
./build.sh x86_64
```

It ends with:

```text
==> Done
  compile:  .../aflplusplus-qnx/out/qnx-x86_64/host/bin/afl-qcc -O1 -g prog.c -o prog
  target:   copy .../aflplusplus-qnx/out/qnx-x86_64/target/bin/* to the QNX target, then run afl-fuzz there
```

- `out/qnx-x86_64/host/bin/afl-qcc` runs on your host. Use it like `qcc`: it compiles with
  QNX's `qcc` and adds AFL++'s instrumentation, which records which branches each input took.
- `out/qnx-x86_64/target/bin/afl-fuzz` is the fuzzer. It runs on the QNX target.

Put the compiler wrapper on your `PATH` for the rest of the codelab:

```bash
export PATH=$PWD/out/qnx-x86_64/host/bin:$PATH
```

---

## Write a fuzz harness
Duration: 4:00

The repository has a small library to practise on, in `examples/records`. `records_parse()`
reads a binary record: `"RC"`, a version byte, a field count, then fields of
`type:u8 len:u8 data[len]` (a name, an id or flags). It has one bug, planted on purpose.

A **fuzz harness** is a function the fuzzer calls once per input. AFL++ uses the same one as
libFuzzer and OSS-Fuzz, so harnesses written for those work unchanged:

```c
/* examples/records/fuzz_records.c */
#include "records.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    struct record r;
    records_parse(data, size, &r);
    records_free(&r);
    return 0;
}
```

The harness passes the input to the code under test and cleans up. It must not keep state
between calls: the fuzzer calls it many thousands of times in one process.

The fuzzer also needs a few valid example inputs (**seeds**) to start from. `seeds/` has one
record with an id and flags but no name:

```bash
cd examples/records
xxd seeds/id-and-flags
```

```text
00000000: 5243 0102 6904 0100 0000 6601 07         RC..i.....f..
```

Build the harness. `-fsanitize=fuzzer` links AFL++'s driver, which provides `main()` and
runs the harness in a loop:

```bash
afl-qcc -O1 -g -fsanitize=fuzzer fuzz_records.c records.c -o fuzz_records
```

---

## Fuzz on the target
Duration: 4:00

Copy the fuzzer, the harness and the seed to the target:

```bash
ssh qnxvm 'mkdir -p /tmp/afl/in /tmp/afl/lib'
scp ../../out/qnx-x86_64/target/bin/afl-fuzz fuzz_records qnxvm:/tmp/afl/
scp seeds/* qnxvm:/tmp/afl/in/
```

Fuzz for 60 seconds:

```bash
ssh qnxvm 'cd /tmp/afl && AFL_NO_UI=1 AFL_SKIP_CPUFREQ=1 \
  ./afl-fuzz -t 2000 -i in -o out-plain -V 60 -- ./fuzz_records > plain.log 2>&1'
```

- `-i in` is the seed folder and `-o out-plain` the output folder; `-V 60` stops after 60
  seconds; `-t 2000` lets each input take up to 2 seconds before it counts as a hang.
- `AFL_NO_UI=1` prints a log instead of the full-screen status display (which you can use
  in an interactive `ssh` session). `AFL_SKIP_CPUFREQ=1` skips a check that reads Linux's
  `/sys`.

Look at the summary in `fuzzer_stats`:

```bash
ssh qnxvm 'cd /tmp/afl/out-plain/default && grep -E "^(corpus_count|saved_crashes) " fuzzer_stats; ls crashes'
```

```text
corpus_count      : 28
saved_crashes     : 7
README.txt
id:000000,sig:06,src:000014,...
id:000001,sig:06,src:000014,...
...
```

The fuzzer started from one seed and found 27 more inputs that reach new code (the
**corpus**). It also saved crashing inputs: `sig:06` means the program was killed by
signal 6 (`SIGABRT`). Look at one and run the program on it (the harness reads an input file
named on its command line):

```bash
ssh qnxvm 'cd /tmp/afl && f=$(ls out-plain/default/crashes/id* | head -1); xxd "$f" | head -2; ./fuzz_records "$f"'
```

```text
00000000: 5243 0111 6e18 0100 0000 0000 0000 0000  RC..n...........
00000010: 0000 0000 0000 0000 0000 0000 0000 6601  ..............f.
Abort (core dumped)
```

The fuzzer turned the seed's id field into a **name** field (`n`, length `0x18`), and the
program aborts. But where, and why? The abort happens later than the bug, and on a different
run the bug might not crash at all. The next step makes it precise.

---

## Find the bug with AddressSanitizer
Duration: 8:00

Most memory errors do not crash on the spot: writing one byte past a buffer usually goes
unnoticed until something else breaks, if it breaks at all. **AddressSanitizer** (ASan) checks
every memory access and stops the program at the first bad one, with a report. With ASan,
each memory error becomes a crash the fuzzer saves.

Build the ASan version. `AFL_USE_ASAN=1` makes `afl-qcc` compile with
`-fsanitize=address` and link ASan's runtime:

```bash
AFL_USE_ASAN=1 afl-qcc -O1 -g -fsanitize=fuzzer fuzz_records.c records.c -o fuzz_records_asan
```

ASan's runtime library ships with the SDK, not with the target, so copy it over, together
with the new program:

```bash
scp $QNX_TARGET/x86_64/lib/libasan.so.8 qnxvm:/tmp/afl/lib/
scp fuzz_records_asan qnxvm:/tmp/afl/
```

Fuzz it:

```bash
ssh qnxvm 'cd /tmp/afl && LD_LIBRARY_PATH=/tmp/afl/lib AFL_NO_UI=1 AFL_SKIP_CPUFREQ=1 \
  on -ad ./afl-fuzz -m none -t 2000 -i in -o out-asan -V 60 -- ./fuzz_records_asan > asan.log 2>&1'
ssh qnxvm 'ls /tmp/afl/out-asan/default/crashes | head -3'
```

```text
README.txt
id:000000,sig:06,src:000000,...
id:000001,sig:06,src:000011,...
```

- `on -ad` starts the fuzzer (and so the program) with address-space layout randomisation
  off. ASan on QNX refuses to start with it on.
- `-m none` lifts AFL++'s memory limit; ASan reserves a lot of address space.
- `LD_LIBRARY_PATH` lets the program find `libasan.so.8`.

`time:281` is in milliseconds: the first crash came after 0.3 s, at input number 896.
Replay it and keep ASan's report in a file on your host:

```bash
ssh qnxvm 'cd /tmp/afl && f=$(ls out-asan/default/crashes/id* | head -1); LD_LIBRARY_PATH=/tmp/afl/lib on -ad ./fuzz_records_asan "$f"' > report.txt 2>&1
head -16 report.txt
```

```text
=================================================================
==359141397==ERROR: AddressSanitizer: heap-buffer-overflow on address 0x000009e00f51 at pc 0x00000804c9a7 bp 0x0000000819f0 sp 0x0000000819d0
WRITE of size 1 at 0x000009e00f51 thread T0
    #0 0x804c9a6  (/data/var/tmp/afl/fuzz_records_asan+0x49a6)
    #1 0x804becf  (/data/var/tmp/afl/fuzz_records_asan+0x3ecf)
    #2 0x804b499  (/data/var/tmp/afl/fuzz_records_asan+0x3499)
    ...

0x000009e00f51 is located 0 bytes to the right of 1-byte region [0x000009e00f50,0x000009e00f51)
allocated by thread T0 here:
    #0 0x10009279f  (/data/var/tmp/afl/lib/libasan.so.8+0x5679f)
    #1 0x804c5b9  (/data/var/tmp/afl/fuzz_records_asan+0x45b9)
    ...
```

A **1-byte write just past a 1-byte heap block**. The target has no symbolizer, so frames
are printed as `program+offset`. Turn them into source lines on your host with the SDK's
`addr2line`. Use the offsets from **your** report: they change with every build. Frames after
`#0` are return addresses, the instruction after the call, so subtract 1 from those. Here:
`0x49a6` (`#0`), `0x3ecf - 1` and, for where the block was allocated, `0x45b9 - 1`:

```bash
ntox86_64-addr2line -f -C -s -e fuzz_records_asan 0x49a6 0x3ece 0x45b8
```

```text
records_parse
records.c:29
LLVMFuzzerTestOneInput
fuzz_records.c:6
records_parse
records.c:25
```

The bad write is at `records.c:29`, and the block was allocated at `records.c:25`:

```c
            out->name = malloc(len);                 /* line 25 */
            ...
            memcpy(out->name, field, len);
            out->name[len] = '\0';                   /* line 29 */
```

The name is `len` bytes long and its terminating `'\0'` needs one more byte.

---

## Fix it and fuzz again
Duration: 4:00

Allocate room for the terminator:

```c
            out->name = malloc(len + 1);
```

Rebuild, copy and fuzz again for 60 seconds. Delete the old copy on the target first: QNX
does not let `scp` overwrite a program that has just run (`scp: dest open ... Failure`):

```bash
AFL_USE_ASAN=1 afl-qcc -O1 -g -fsanitize=fuzzer fuzz_records.c records.c -o fuzz_records_asan
ssh qnxvm 'rm -f /tmp/afl/fuzz_records_asan'
scp fuzz_records_asan qnxvm:/tmp/afl/
ssh qnxvm 'cd /tmp/afl && LD_LIBRARY_PATH=/tmp/afl/lib AFL_NO_UI=1 AFL_SKIP_CPUFREQ=1 \
  on -ad ./afl-fuzz -m none -t 2000 -i in -o out-fixed -V 60 -- ./fuzz_records_asan > fixed.log 2>&1'
ssh qnxvm 'grep -E "^(corpus_count|saved_crashes|saved_hangs) " /tmp/afl/out-fixed/default/fuzzer_stats'
```

```text
corpus_count      : 23
saved_crashes     : 0
saved_hangs       : 6
```

No crashes. `saved_hangs` counts inputs that took longer than `-t` (2 seconds). Replay them to
see whether they are real:

```bash
ssh qnxvm 'cd /tmp/afl && for h in out-fixed/default/hangs/id*; do s=$(date +%s); LD_LIBRARY_PATH=/tmp/afl/lib on -ad ./fuzz_records_asan "$h" >/dev/null 2>&1; echo "exit $? in $(( $(date +%s) - s ))s"; done'
```

```text
exit 0 in 0s
exit 0 in 1s
...
```

Each one finishes at once: these were slow starts of a new ASan process, not loops in the
parser. A real hang would still be running when replayed.

Two habits make a clean run stronger:

- **Keep the corpus.** `out-fixed/default/queue/` holds every input that reached new code.
  Copy it back and use it as the seeds next time, so the next run starts where this one ended.
- **Keep the crashing inputs as regression tests.** Running the harness on the old crash file
  must now exit 0.

Negative
: Fuzzing finding nothing in 60 seconds is not a proof. Fuzz longer (hours) before a release,
and again after changes to the parser.

### If afl-fuzz stops early

- `Unable to request new process from fork server (OOM?)` in the first second, with ASan
  builds: this happened now and then in our setup, and its cause is not established. Delete the
  output folder and run the command again. `qtk fuzz` (the optional step below) does that for you.
- `No space left on device`: QNX images made with `mkqnximage` have a small `/data`, which
  holds `/tmp`. Delete old output folders in `/tmp/afl`.

---

## Fuzz a resource manager
Duration: 10:00

On QNX, drivers, filesystems and services are **resource managers**: ordinary processes that
receive `open`, `read`, `write` and `devctl` requests as messages. They parse whatever their
clients send, so they deserve fuzzing, and because they are ordinary processes, the fuzzer
can measure their coverage and ASan can check them.

`resmgr/rmfuzz.c` is a harness that does this inside one process: it registers your resource
manager's path, serves it from a thread, and turns each fuzz input into a sequence of calls on
that path (open, write, read, lseek, devctl, close). Every call goes through the kernel as a
real message and is handled by your own handlers.

The repository includes `ringdev`, an example resource manager that stores what you write and
has three `devctl` commands, and three bugs planted on purpose. Describing it to `rmfuzz` takes
one structure (`resmgr/example/fuzz_ringdev.c`):

```c
static const int dcmds[] = {DCMD_RING_RESIZE, DCMD_RING_STATS, DCMD_RING_TAG, DCMD_RING_CLEAR};

const struct rmfuzz_target rmfuzz_target = {
    .attach = ringdev_attach, /* calls resmgr_attach() for the path rmfuzz gives it */
    .reset = ringdev_reset,   /* back to the initial state before each input */
    .dcmds = dcmds,
    .ndcmds = sizeof dcmds / sizeof dcmds[0],
};
```

`ringdev_attach()` is the part of a resource manager's `main()` that calls `resmgr_attach()`,
with one change: it adds the flags `rmfuzz` passes (`_RESMGR_FLAG_SELF`, without which QNX does
not let a process open a path it registered itself).

Build, fuzz and triage it with the scripts in the repository (from the repository's top
folder):

```bash
cd ../..
targets/ringdev/build.sh x86_64
./run-target.sh ringdev qnxvm 90 asan
```

```text
fuzzing ringdev (asan) on qnxvm for 90s
run_time          : 90
corpus_count      : 115
bitmap_cvg        : 0.21%
saved_crashes     : 14
saved_hangs       : 0
```

`run-target.sh` does what you did by hand in the previous steps and copies the results to
`out/qnx-x86_64/results/ringdev-asan/`. `triage.sh` replays every crash with the ASan build on
the target, symbolises the stacks on the host and groups the crashes by place:

```bash
./triage.sh ringdev qnxvm out/qnx-x86_64/results/ringdev-asan/crashes asan
```

```text
  1  heap-buffer-overflow WRITE
     io_write@ringdev.c:65 serve@rmfuzz.c:72
     e.g. id:000005
  6  heap-buffer-overflow READ
     io_devctl@ringdev.c:127 serve@rmfuzz.c:72
     e.g. id:000000
  7  global-buffer-overflow WRITE
     io_devctl@ringdev.c:127 serve@rmfuzz.c:72
     e.g. id:000002
```

Fourteen crashes, three distinct problems in two handlers:

- `io_write@ringdev.c:65`: the write handler's capacity check is off by one.
- `io_devctl@ringdev.c:127`: the `DCMD_RING_TAG` handler copies the client's whole message into
  a 16-byte label. A long message overflows the label (`WRITE`); a short one makes it read past
  the received data (`READ`).

To watch what one input does, run it with `RMFUZZ_DEBUG=1`, which prints each call
`rmfuzz` makes and its result. Take the `io_write` crash (its `id` is in the triage output):

```bash
scp out/qnx-x86_64/results/ringdev-asan/crashes/id:000005* qnxvm:/tmp/afl/crash
scp out/qnx-x86_64/targets/ringdev/fuzz_ringdev qnxvm:/tmp/afl/
ssh qnxvm 'cd /tmp/afl && od -A d -t x1 crash; RMFUZZ_DEBUG=1 LD_LIBRARY_PATH=/tmp/afl/lib on -ad ./fuzz_ringdev crash 2>&1 | head -8'
```

```text
0000000 02 41 00 03 62 63 f8 03 03 10 00
0000011
rmfuzz: dispatch_create
rmfuzz: attach
rmfuzz: dispatch_context_alloc
rmfuzz: open /dev/rmfuzz.359800858 = 4 (ok)
=================================================================
==359800858==ERROR: AddressSanitizer: heap-buffer-overflow on address 0x00000af016e0 at pc 0x000008053584 bp 0x000000182cf0 sp 0x000000182cd0
WRITE of size 1 at 0x00000af016e0 thread T1
```

The input is one operation: `02` is a `write` on the first file descriptor, `41 00` its
length (65 bytes, filled with zeros after the input's last byte). The write never returns:
ASan stops the resource manager's thread (`T1`) inside `io_write`, which accepts one byte
more than the ring holds. `resmgr/README.md` describes every operation byte.

To fuzz your own resource manager, follow the three steps in `resmgr/README.md`: split the
`resmgr_attach()` call out of `main()`, write the `rmfuzz_target` structure, and build it like
`targets/ringdev/build.sh` does.

---

## One command, for CI (optional)
Duration: 4:00

[qtk](https://github.com/alanahmet/qtk), the QNX Target Kit, wraps the steps above in one
command: it copies the fuzzer, the program, the ASan runtime and the seeds, fuzzes, copies the
results back, replays each crash and groups them by source line. It exits 1 if anything
crashed, and writes JUnit XML for CI:

Install qtk as its README describes, tell it about your target once, and fuzz the ASan build
of the records parser (from the repository's top folder, with the bug back in):

```bash
qtk target add vm qnxvm
qtk fuzz examples/records/fuzz_records_asan --seeds examples/records/seeds --time 60 \
  --afl-fuzz out/qnx-x86_64/target/bin/afl-fuzz --junit fuzz.xml
```

```text
copying afl-fuzz, the target and the seeds
fuzzing fuzz_records_asan for 60s
copying the results back
replaying 2 crash(es)
run_time 60, ..., corpus_count 22, edges_found 30, saved_crashes 2

2 crashes: AddressSanitizer: heap-buffer-overflow WRITE at records_parse (.../examples/records/records.c:29)
  at records_parse (.../examples/records/records.c:29)
  at LLVMFuzzerTestOneInput (.../examples/records/fuzz_records.c:6)
  ...
  e.g. fuzz-fuzz_records_asan/crashes/id_000000,sig_06,src_000014,...
3 inputs timed out: fuzz-fuzz_records_asan/hangs

FAILED: 2 crashes; results in fuzz-fuzz_records_asan
```

The exit code is 1, so a CI job fails, and `fuzz.xml` has one failed test case per crash site.
The crash files are renamed (`:` becomes `_`) so they can also be copied to Windows.

`qtk doctor` checks that the target and your host have what this needs (SSH, memory, the SDK
tools, `afl-fuzz`).

---

## Fuzz responsibly
Duration: 1:00

- Fuzz **your own code and open-source code**. `targets/` in the repository has ready harnesses
  for libraries from [qnx-ports](https://github.com/qnx-ports) (dlt-daemon, CANdb, zenoh-pico,
  cJSON).
- When you find a bug in someone else's project, **report it to its maintainers first**, and
  do not publish a crashing input before it is fixed.

---

## Congratulations
Duration: 1:00

You fuzzed C code and a resource manager on a QNX 8.0 target. You:

- built AFL++ for QNX and fuzz targets with `afl-qcc`,
- wrote a libFuzzer-style harness and ran `afl-fuzz` on the target,
- used AddressSanitizer and the SDK's `addr2line` to turn a crash into a source line,
- checked a fix by fuzzing again,
- fuzzed a resource manager's message handlers with `rmfuzz`.

### Learn more

- [aflplusplus-qnx](https://github.com/alanahmet/aflplusplus-qnx): the port, its patches, and
  `resmgr/README.md` for the resource-manager harness.
- [AFL++ documentation](https://aflplus.plus/docs/): dictionaries, parallel fuzzing, and
  writing good harnesses.
- QNX's documentation on resource managers, in the QNX SDP 8.0 help.
