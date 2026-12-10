# Devpost submission draft — AFL++ for QNX 8.0

Paste each section into the matching Devpost field. Replace `REPO_URL`, `QTK_URL`, `VIDEO_URL`
and `CODELAB_PR_URL` once they exist.

## Project name
AFL++ for QNX 8.0

## Elevator pitch (one line, ≤ 200 characters)
AFL++, a widely used open-source fuzzer, ported to QNX 8.0: fuzz C/C++ libraries and QNX
resource managers on the target, with AddressSanitizer and crash triage to source lines.

## Category
Open-Source Contribution & Ports

## About the project

### Inspiration
Code that parses input from outside (CAN frames, log messages, network packets, `devctl`
requests) is where memory bugs hide, and unit tests only check the inputs someone thought of.
Fuzzing finds the rest, and automotive cybersecurity work (ISO/SAE 21434) recommends it. But
AFL++, a widely used fuzzer, had no QNX support: its v5.03c source does not mention
QNX. So QNX code could not be fuzzed with AFL++ on the target, with QNX's libc, kernel and message passing.

### What it does
- **A port of AFL++ v5.03c to QNX 8.0** as six small patches and one build script.
  `./build.sh x86_64` fetches the pinned upstream commit, applies the patches and builds:
  - `afl-qcc` / `afl-q++` for the host: compile with QNX's `qcc` and add AFL++'s instrumentation
    (its GCC plugin, built against the plugin headers that ship with the SDK's GCC 12.2);
  - `afl-fuzz`, `afl-showmap`, `afl-tmin`, `afl-cmin`, `afl-analyze` for the target.
- **AddressSanitizer on QNX**: `AFL_USE_ASAN=1` links the SDK's sanitizer runtimes, which `qcc`
  does not add by itself; the fuzzer runs under `on -ad`, which ASan on QNX needs.
- **Fuzzing QNX resource managers** (`resmgr/rmfuzz.c`): the harness registers your resource
  manager's path inside the fuzzed process, serves it from a dispatch thread, and turns each
  input into `open`, `read`, `write`, `lseek`, `devctl` and `close` calls. Every call goes
  through the kernel as a real message to your own handlers, so the fuzzer sees their coverage
  and ASan checks them. Plugging in a resource manager takes one struct.
- **Triage**: `triage.sh` replays each crash on the target and groups the crashes into
  distinct bugs with source lines, using the SDK's `addr2line`, or `dumper`'s cores and the
  SDK's `gdb`.
- **Ready-made targets** for open-source libraries that QNX has ported (dlt-daemon, CANdb,
  zenoh-pico, cJSON).
- **A codelab** in the qnx/codelabs format: build the port, fuzz a library, find a bug with
  ASan, fix it, fuzz a resource manager.
- **One command for CI** through our second entry, qtk: `qtk fuzz` runs a session on the
  target and fails the build with a JUnit report if anything crashed.

### Where the QNX-specific parts are (for judges)
- `patches/0001` and `0002`: cross-compiling `afl-fuzz` with `qcc`; QNX has no SysV shared
  memory, so AFL++ uses its `shm_open` mode; no `<endian.h>`, `d_type` or `syscall()`.
- `patches/0003` and `0005`: `afl-cc` runs on the build host, so it now recognises QNX's
  compilers (`qcc`, `q++`, `nto*-gcc`), leaves out `-ldl`, and links the sanitizer runtimes.
- `patches/0004`: a bug the port exposed (`unlink(NULL)` in `afl-tmin` and `afl-analyze`
  exit handlers), fixed for every platform.
- `patches/0006`: the fork server retries a failed `fork()` (seen in our setup; cause not
  established).
- `resmgr/`: the resource-manager harness and `ringdev`, an example resource manager with three
  planted bugs. Its README explains the QNX parts: `_RESMGR_FLAG_SELF`, and a dispatch thread
  that only lives during each input, because AFL++'s persistent mode stops the process between
  inputs.
- `run-target.sh`, `triage.sh`, `targets/common.sh`: ASan on QNX (`on -ad`, the SDK's
  `libasan` copied over, no core dumps of 1.8 GB ASan processes on a small `/data`).
- `tests/upstream-checks.sh`: AFL++'s own checks, compiled on the host and run on the target.
- `docs/codelab/fuzz-qnx-aflplusplus/`: the codelab.

### How we built it
- **Target:** QNX SDP 8.0 on Ubuntu 24.04 under WSL 2; a QNX 8.0 x86_64 image from
  `mkqnximage` in QEMU/KVM, with 4 CPUs and 8 GB of RAM.
- **Upstream first:** the repository is a set of patches against a pinned AFL++ commit, not a
  fork, so each change is small, explained, and ready to offer upstream.
- **Checked on the device:** AFL++'s own test scripts were split so compiling happens on the
  host and running on the QNX target, and give 18 passed, 0 failed, 2 skipped (the two skipped
  checks need Python or bash, which the QEMU image lacks).
- **Every claim from a run:** the codelab was followed step by step from a fresh clone against
  the QEMU target, and its outputs come from that run.
- **Built with Claude Code**, with a skill that records every QNX fact we verified on the VM.

### Challenges we ran into
- **No SysV shared memory.** AFL++'s coverage map normally uses `shmget`; on QNX the port uses
  AFL++'s POSIX `shm_open` mode.
- **The compiler wrapper describes the wrong machine.** `afl-cc` runs on the Linux host, so its
  `#ifdef`s say Linux while the output is for QNX: it had to recognise QNX's compilers itself.
- **Resource managers and persistent mode.** With the dispatch thread alive when AFL++ stops
  the process between inputs, the fuzzer lost track of the stopped process and started a new
  one for every input. The harness now runs the dispatch thread only during an input.
- **A process cannot open its own path** unless `resmgr_attach()` gets `_RESMGR_FLAG_SELF`.
- **ASan processes are large** (about 1.8 GB each in our setup, two alive while fuzzing): core dumps
  filled the target's disk, so triage turns them off, and the VM needs 8 GB.
- **A fork server that sometimes stopped at once.** In our setup some ASan sessions ended in
  their first second with "Unable to request new process from fork server". Patch 6 retries
  the `fork()`, which made it rare, and `qtk fuzz` restarts such a session. The cause is not
  established, and we say so.
- **Following our own codelab** caught two mistakes before readers could: `scp` cannot replace
  a program that has just run on QNX, so the "fix" step was silently fuzzing the old binary;
  and code addresses change with every build, so the `addr2line` step now uses the reader's
  own offsets.

### Accomplishments that we're proud of
- AFL++'s own checks pass on QNX: 18 passed, 0 failed, 2 skipped.
- Resource managers fuzzed through real kernel messages with coverage of their handlers: in a
  10-minute ASan run the fuzzer found 2 of the 3 bugs planted in `ringdev` (the first after
  2 seconds), and the fixed build stayed clean in a 10-minute campaign.
- A codelab that takes a reader from nothing to a fuzzed library and a fuzzed resource manager,
  checked step by step on QNX.

### What we learned
How AFL++'s fork server, persistent mode and shared memory work, what changes on a
microkernel where drivers are ordinary processes, and how QNX's resource-manager framework,
`dumper` and the SDK's sanitizers behave under a fuzzer.

### What's next
- Offer the patches to AFL++ upstream.
- Run on aarch64 hardware (it builds; we had no aarch64 target).
- Establish the cause of the occasional fork-server stop at session start.
- Harnesses for more open-source libraries, with any findings going to their maintainers first.

## Built with
c, qnx, qnx-sdp-8.0, qcc, aflplusplus, gcc-plugin, addresssanitizer, gdb, addr2line, qemu, wsl, bash, claude-code

## Links
- Code: REPO_URL (AGPL-3.0, the same as AFL++)
- Codelab PR: CODELAB_PR_URL
- Companion tool: QTK_URL (`qtk fuzz`)
- Video: VIDEO_URL

## Note on QNX results
All figures above are about software we fuzzed (our examples and open-source libraries). We
publish no performance or functional evaluations of QNX itself.
