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
[aflplusplus-qnx](https://github.com/alandevagent/aflplusplus-qnx) builds it for QNX 8.0: you
compile on your host with QNX's own `qcc`, and the fuzzer runs **on the QNX target**, so your
code is tested with QNX's libc, kernel and message passing.

In this codelab you will:

- build AFL++ for QNX 8.0,
- write a fuzz harness for a small C library and fuzz it on a QNX target,
- add AddressSanitizer so a one-byte heap overflow becomes a crash with a source line,
- fix the bug and check the fuzzer no longer finds it,
- find a bug in a QNX resource manager that does not crash, with `rmsan`,
- fuzz the resource manager through real messages and pulses, and see which findings an
  ordinary user can reach,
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

The QNX codelabs at https://github.com/qnx/codelabs explain running QNX in QEMU in more detail.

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
git clone https://github.com/alandevagent/aflplusplus-qnx.git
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
  off. In our setup ASan builds did not start with it on.
- `-m none` lifts AFL++'s memory limit; ASan reserves a lot of address space.
- `LD_LIBRARY_PATH` lets the program find `libasan.so.8`.

`sig:06` means the program ended with SIGABRT, which is how ASan stops it after a report.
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

Rebuild, copy and fuzz again for 60 seconds. Delete the old copy on the target first: in our
setup `scp` could not replace a program right after it had run (`scp: dest open ... Failure`):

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

Each one finishes at once, so none is a loop in the parser: a real hang would still be running
when replayed. In our setup such entries came with fuzzed processes that stayed stopped after
an input in persistent mode (see "If afl-fuzz stops early"); why that happens is not established.

Two habits make a clean run stronger:

- **Keep the corpus.** `out-fixed/default/queue/` holds every input that reached new code.
  Copy it back and use it as the seeds next time, so the next run starts where this one ended.
- **Keep the crashing inputs as regression tests.** Running the harness on the old crash file
  must now exit 0.

Negative
: Fuzzing finding nothing in 60 seconds is not a proof. Fuzz longer (hours) before a release,
and again after changes to the parser.

### If afl-fuzz stops early

- `Unable to request new process from fork server (OOM?)`, with ASan builds: in our setup,
  fuzzed processes that stayed behind after a timeout used up the memory. Look for them with
  `pidin family` and end them with `kill -9`, or add `AFL_FUZZER_LOOPCOUNT=1` to the command
  so that each process runs one input and exits (much slower). `afl-qnx fuzz`, used later in
  this codelab, ends them for you and resumes a session that stops making progress.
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
that path: open, write, read, devctl, close, but also messages whose header claims more data
than was sent, pulses, `ionotify` and calls that give up after 10 ms. Every call goes through
the kernel as a real message and is handled by your own handlers.

The repository includes `ringdev`, an example resource manager that stores what you write,
with seven bugs planted on purpose. Describing it to `rmfuzz` takes one structure
(`resmgr/example/fuzz_ringdev.c`):

```c
static const int dcmds[] = {DCMD_RING_RESIZE, DCMD_RING_STATS, DCMD_RING_TAG, DCMD_RING_CLEAR, DCMD_RING_WAIT};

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

### A bug that does not crash

Before fuzzing, look at the bug the fuzzer is best at finding here, because nothing else
shows it. A `devctl` message has a header that says how many bytes of data follow. A client
can send the header and fewer bytes. The resource manager's receive buffer is larger than the
message, so a handler that trusts the header reads leftovers of earlier messages: no crash,
and ASan is silent, because the read stays inside the buffer.

`rmsan`, in `resmgr/rmsan.c`, marks the bytes the client did not send as off-limits for ASan
while a handler runs. It is linked in with linker flags, with no change to the driver's
source. `afl-qnx resmgr-check` starts a resource manager on the target, runs a client against
it, and reports what was seen. `ringclient short` sends exactly such a short message (from the
repository's top folder):

```bash
cd ../..
targets/ringdev/build.sh x86_64
T=out/qnx-x86_64/targets
./afl-qnx resmgr-check $T/ringdev/ringdev.rmsan --push $T/ringdev/ringclient \
  --wait-for /dev/rmcheck --client "./ringclient /dev/rmcheck short" --show-clients -- /dev/rmcheck
```

```text
ringdev.rmsan on qnxvm: clients ran
short resize           -1 Invalid argument
close                  0
1 distinct finding:
  1. read past the received message (rmsan) in io_devctl (ringdev.c:146)  (1 time)
     rmsan: read of 4 byte(s) at offset 16 of a message of which the client sent only 16 byte(s)
```

The client sent 16 bytes; the handler at line 146 read 4 more. Run the same command with the
corrected driver, `$T/ringdev-fixed/ringdev.rmsan`, and it says `rmsan and ASan reported
nothing`. You can do this with any resource manager and its own clients or tests:
`./afl-qnx resmgr-link --libs` prints the flags to link rmsan in.

### Fuzz it

`afl-qnx fuzz` does what you did by hand in the earlier steps, for a target folder in
`targets/`: it builds, copies everything to the target, fuzzes under ASan with rmsan, replays
every saved input, groups them by source line, makes each reproducer small with `afl-tmin`,
and writes a report:

```bash
./afl-qnx fuzz ringdev --time 300
```

```text
building ringdev ...
fuzzing ringdev on qnxvm for 300 s ...
grouping what was found ...
making the reproducers small ...
sending each finding from outside, as root and as an ordinary user ...
target   ringdev (ASan + rmsan) on qnxvm, QNX 8.0.0
fuzzed   302 s, corpus of 147 inputs
found    5 distinct findings in 27 saved inputs
   1. read past the received message (rmsan) in io_devctl (ringdev.c:146)
      reachable without root: yes
      out/qnx-x86_64/report/ringdev/reproducers/01-read-past-the-received-message-rmsan.bin (3 bytes)
   2. read past the received message (rmsan) in io_devctl (ringdev.c:169)
      reachable without root: yes
      out/qnx-x86_64/report/ringdev/reproducers/02-read-past-the-received-message-rmsan.bin (3 bytes)
   3. heap-buffer-overflow, read in io_devctl (ringdev.c:169)
      reachable without root: yes
      out/qnx-x86_64/report/ringdev/reproducers/03-heap-buffer-overflow-read.bin (11 bytes)
   4. heap-use-after-free, read in wake_waiters (ringdev.c:63)
      reachable without root: yes
      out/qnx-x86_64/report/ringdev/reproducers/04-heap-use-after-free-read.bin (4 bytes)
   5. negative-size-param in on_expire (ringdev.c:235)
      reachable without root: no
      out/qnx-x86_64/report/ringdev/reproducers/05-negative-size-param.bin (3 bytes)
report   out/qnx-x86_64/report/ringdev/index.html
```

Your findings will differ: fuzzing is random, and a short run finds some of the seven bugs,
not all. What the lines say:

- **Finding 1** is the short message from the previous step, found by the fuzzer by itself.
- **Findings 2 and 3** are one bug: the `DCMD_RING_TAG` handler copies the byte count the
  client claims into a 16-byte label. When the client sent fewer bytes, rmsan reports the
  read past what was sent (finding 2), and ASan the read past the end of the driver's receive
  buffer (finding 3). Other runs also show it as a write past the label.
- **Finding 4**: a client waiting in `DCMD_RING_WAIT` gave up (every call gives up after
  10 ms), and the driver kept it on its list of waiters after freeing its record.
- **Finding 5**: the driver's expiry timer drops more bytes than are stored. Timers send
  **pulses**; the harness sends pulses with every code the driver registered, so this path
  runs without waiting for a timer.
- **Reachable without root.** Inside the fuzzer the client is root, so every permission
  check passes. `afl-qnx` therefore starts the driver on its own and sends each finding's
  input again from outside, as an ordinary user (`on -u qnxuser`). *Yes* means any user who
  can open the device can trigger it. Finding 5 needs a pulse: the replay sends it with
  `MsgSendPulse()` on its open file, which worked as root and failed with `EPERM` as
  `qnxuser` on our target, so the answer is *no*.

Open `out/qnx-x86_64/report/ringdev/index.html` in a browser: each finding has its source
lines, the stack, the reproducer's bytes and the command that replays it on the target.

To fuzz your own resource manager, follow the steps in `resmgr/README.md`: split the
`resmgr_attach()` call out of `main()`, write the `rmfuzz_target` structure, and add a
`targets/<name>/build.sh` like `targets/ringdev/build.sh`.

---

## One command, for CI (optional)
Duration: 3:00

`afl-qnx fuzz` ends with exit status 1 when it found something, and writes a JUnit file next
to the HTML report, so a CI job can fuzz on a QNX target for a fixed time and fail:

```bash
./afl-qnx fuzz records --time 60; echo "exit status $?"
```

```text
building records ...
fuzzing records on qnxvm for 60 s ...
grouping what was found ...
making the reproducers small ...
target   records (ASan) on qnxvm, QNX 8.0.0
fuzzed   62 s, corpus of 28 inputs
found    1 distinct finding in 6 saved inputs
   1. heap-buffer-overflow, write in records_parse (records.c:29)
      out/qnx-x86_64/report/records/reproducers/01-heap-buffer-overflow-write.bin (7 bytes)
report   out/qnx-x86_64/report/records/index.html
exit status 1
```

`out/qnx-x86_64/report/records/junit.xml` has one failed test case per finding. The corpus
the fuzzer built is kept in `out/qnx-x86_64/corpus/records/`, and the next run starts from it.
After a fix, `./afl-qnx replay records out/qnx-x86_64/report/records/reproducers/*` runs the
saved reproducers on the target and says whether each still shows its finding.

[qtk](https://github.com/alandevagent/qtk), the QNX Target Kit, has a `qtk fuzz` command that
runs one program from Windows or Linux, with the same JUnit output.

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
- found a resource-manager bug that does not crash with `rmsan`,
- fuzzed a resource manager's message handlers with `rmfuzz` and `afl-qnx`, and checked which
  findings an ordinary user can reach.

### Learn more

- [aflplusplus-qnx](https://github.com/alandevagent/aflplusplus-qnx): the port, its patches, and
  `resmgr/README.md` for the resource-manager harness.
- [AFL++ documentation](https://aflplus.plus/docs/): dictionaries, parallel fuzzing, and
  writing good harnesses.
- QNX's documentation on resource managers, in the QNX SDP 8.0 help.
