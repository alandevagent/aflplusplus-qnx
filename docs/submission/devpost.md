# Devpost submission draft — AFL++ for QNX 8.0

Paste each section into the matching Devpost field. Replace `VIDEO_URL` once the video is uploaded (the repository addresses assume the
GitHub repositories are created as `alandevagent/aflplusplus-qnx` and `alandevagent/qtk`); fill the pull-request lines with the pull requests we opened, merged or not
(the rules ask for them "if you opened one").

## Project name
AFL++ for QNX: fuzz resource managers on the QNX target

## Elevator pitch (one line, ≤ 200 characters)
AFL++ ported to QNX 8.0, plus rmsan: fuzz and check QNX resource managers through real
messages, with ASan, a bounds check for client messages, and "reachable without root".

## Category
Open-Source Contribution & Ports

## About the project

### Inspiration
On QNX, drivers and services are resource managers: ordinary processes that parse whatever
their clients send. QNX's own security guide warns that a message's length fields come from
the client and cannot be trusted. Regulated markets that QNX serves ask for fuzz testing: the
FDA's February 2026 premarket cybersecurity guidance asks medical-device makers for evidence
of it. But AFL++, a widely used open-source fuzzer, had no QNX support.

### What it does
- **AFL++ v5.03c on QNX 8.0**, as six small patches and a build script. `afl-qcc` instruments
  with QNX's `qcc` on the host; `afl-fuzz` runs on the target, so code is tested with QNX's
  libc, kernel and message passing, under AddressSanitizer.
- **`afl-qnx`, one front-end.** `afl-qnx fuzz <target>` checks the setup and says what to fix,
  builds, fuzzes on the target, starts the fuzzer again if a session stops early, replays every
  saved input under ASan, groups them into distinct findings at source lines, minimises a
  reproducer for each with `afl-tmin` on the target, and writes an HTML report, JUnit and JSON.
  Exit status 1 on findings, for CI.
- **Resource managers fuzzed through the kernel.** `rmfuzz` runs a driver's own handlers in the
  fuzzed process and drives them with real messages: `open`/`read`/`write`/`devctl`, raw
  messages whose header claims more than was sent, `_IO_MSG`, `ionotify`, `O_NONBLOCK`, and
  pulses for every code the driver registered, so timer and interrupt events that reach the
  driver as pulses run with no hardware. Every call has a 10 ms timeout, so parked clients
  and unblock handlers run too.
- **rmsan, a message-bounds sanitizer.** A handler that reads more of its message than the
  client sent reads leftovers of earlier messages: nothing crashes and plain ASan is silent,
  because the read stays inside the receive buffer. rmsan poisons the bytes the kernel did not
  deliver while a handler runs, so such a read is reported with the byte counts and the source
  line. It is linked in with `--wrap` flags, **no source change**, and works without the
  fuzzer: `afl-qnx resmgr-check` runs a driver with its ordinary clients and tests.
- **Reachable without root?** Inside the fuzzer the client is root, so every permission check
  passes. `afl-qnx` sends each finding again from outside, to the driver started on its own,
  as root and as an ordinary user (`on -u`), and the report says yes, no, or not shown from
  outside (findings that need the driver's own pulses).
- **Upstream contributions:** a two-line fix for a read past the payload in COVESA dlt-daemon,
  found on the QNX target, merged by the maintainers (https://github.com/COVESA/dlt-daemon/pull/935); an
  `unlink(NULL)` fix the port exposed, merged into AFL++ (https://github.com/AFLplusplus/AFLplusplus/pull/2966);
  QNX support for AFL++, in review (https://github.com/AFLplusplus/AFLplusplus/pull/2967);
  AFL++ build files for qnx-ports/build-files, prepared.
- **A codelab** in the qnx/codelabs format, and a page on how resource managers break and
  which tool finds each kind.

### Where the QNX-specific parts are (for judges)
- `resmgr/rmfuzz.c`: `_RESMGR_FLAG_SELF`, raw `MsgSendv` with claimed lengths, pulses through
  a wrapped `pulse_attach()`, `TimerTimeout` on every call, a dispatch thread that lives only
  during an input (AFL++'s persistent mode stops the process between inputs), and a replay
  mode that sends inputs to a normally started driver as any user.
- `resmgr/rmsan.c`: poisons `ctp->msg` past `ctp->info.msglen`; follows `MsgRead*`,
  `resmgr_msgread*`, `resmgr_msgget*` and `resmgr_msg_again()` (a parked client's message is
  reloaded into the buffer, so the length then comes from `MsgInfo()`'s `srcmsglen`).
- `patches/`: `qcc` cross-builds, `shm_open` instead of SysV shared memory, QNX's compilers in
  `afl-cc`, sanitizer runtimes, a fork retry; plus an `unlink(NULL)` fix the port exposed.
- `afl-qnx`: ASan on QNX (`on -ad`, the SDK's `libasan`, no cores of 1.8 GB processes), the
  SDK's `addr2line`, `on -u` for the unprivileged replay.
- `docs/resmgr-bug-classes.md`: seven ways a resource manager breaks, each with QNX's correct
  call and a planted example in `ringdev`, and an honest "not covered" list.
- `ports/AFLplusplus`: build files in the qnx-ports layout.

### How it meets the judging criteria
- **Technological Implementation:** AFL++ builds with `qcc` and runs on the QNX 8.0 target.
  AFL++'s own checks give 18 passed, 0 failed, 2 skipped there, and `resmgr/test.sh` checks
  every planted bug and the corrected driver on the target.
- **Design:** one command from source to report. `afl-qnx fuzz <target>` checks the setup,
  builds, fuzzes, replays, groups the findings, minimises a reproducer for each and writes
  HTML, JUnit and JSON, with an exit status for CI. A codelab takes a new user through it.
- **Potential Impact:** QNX runs where a system must keep answering: cars, medical devices,
  industrial control. There a driver that acts on bytes its client never sent, or stops
  answering, is a fault even when nothing crashes. Regulated markets ask for fuzz testing (the
  FDA's February 2026 premarket cybersecurity guidance asks medical-device makers for evidence
  of it), and before this port AFL++ had no QNX support. Why QNX fits: its drivers and
  services are ordinary processes that take requests as messages, so each one can be fuzzed
  with coverage and AddressSanitizer like any program, on the target, and rmsan can compare
  what a handler reads with what the kernel delivered. It has already produced a two-line fix
  for COVESA dlt-daemon and a fix in AFL++ itself, both merged upstream, and QNX support for
  AFL++, now in review.
- **Innovation & AI Creativity:** rmsan reports a kind of bug that a crash signal and plain
  ASan do not show, by using how QNX delivers messages; "reachable without root" replays each
  finding as an ordinary user. How the AI agent was used, and how its work was checked, is
  under "Built with an AI agent, and how".

Bonus prizes this entry is put forward for: **Best Use of QNX-specific Technologies**
(resource managers, native message passing and pulses: `resmgr/rmfuzz.c`, `resmgr/rmsan.c`)
and **Best Codelab/Tutorial** (address under Links).

### How we built it
- **Target:** QNX SDP 8.0 on Ubuntu 24.04 under WSL 2; a QNX 8.0 x86_64 image from
  `mkqnximage` in QEMU/KVM, 4 CPUs and 8 GB of RAM.
- **Upstream first:** a set of patches against a pinned AFL++ commit, not a fork.
- **Checked on the device:** AFL++'s own checks, split into a host half and a target half,
  give 18 passed, 0 failed, 2 skipped on QNX. `resmgr/test.sh` checks every planted bug and
  the corrected driver on the target.
- **Real third-party code:** the dev-can-linux CAN driver (GPL-2.0) runs its own test suite
  under rmsan with no report: rmsan checked 105 messages, 80 of them shorter than the
  receive buffer, and the test results match the build without rmsan (some tests need CAN
  hardware we do not have and fail in both builds).
- **A real QNX resource manager under the fuzzer:** QNX's open-source epoll service, built
  from its unmodified sources with rmsan linked in, fuzzed through its own API and raw
  messages (`targets/epoll`); any findings go to the maintainers.

### Built with an AI agent, and how
This was built with Claude Code as the engineer at the keyboard, under rules we set:
- **No QNX fact without checking it.** Every QNX behaviour we rely on (`_RESMGR_FLAG_SELF`,
  what `timeout` returns, which users the image has, how `on -u` sets the group) was tried on
  the target first and written into a notes file the agent reads before acting.
- **Real code corrected the tool.** Run on the CAN driver, rmsan reported a read that was not
  a bug: the driver re-runs parked readers with `resmgr_msg_again()`, which reloads the client's
  message into the buffer. rmsan now follows that call; the driver's tests then gave no report.
- **A sceptical reviewer.** A second agent that had not seen the work scored the plan against
  the judging criteria three times; its corrections were adopted, and claims it found too
  strong were cut.
- **What the agent got wrong**, and was caught: claims written before they were measured, a
  campaign result read from a binary that had not been relinked, and three standards citations
  in a draft, of which only the FDA one could be confirmed from the source; the others were
  removed.

### Challenges we ran into
- **No SysV shared memory**, so AFL++ uses its POSIX `shm_open` mode.
- **The compiler wrapper describes the wrong machine:** `afl-cc` runs on the Linux host and
  had to recognise QNX's compilers itself.
- **Persistent mode and threads:** with the dispatch thread alive when AFL++ stops the process
  between inputs, persistent mode did not work in our setup. The harness runs the thread only
  during an input.
- **A process cannot open its own path** unless `resmgr_attach()` gets `_RESMGR_FLAG_SELF`.
- **ASan processes are large** (about 1.8 GB each in our setup), so cores are turned off and
  the target needs 6 GB of RAM or more (our VM has 8 GB).
- **Sessions that stopped with "Unable to request new process from fork server".** We
  measured it instead of guessing: in persistent mode, a fuzzed process sometimes stayed
  behind after a recorded timeout, each holding about 1.8 GB under ASan, until `fork()` had
  too little memory. One input per process avoided it but was much slower, so `afl-qnx`
  keeps persistent mode and its watchdog ends such processes, and resumes any session that
  stops making progress. Why the process is left behind is not established, and we say so.

### Accomplishments that we're proud of
- rmsan: a bug class that a crash signal and plain ASan do not show, found by the fuzzer and
  by ordinary tests, on unchanged sources.
- One command fuzzes our example driver and reports each bug at its source line, with a
  minimised reproducer and whether a client without root can reach it; the corrected driver
  comes out clean.
- Two fixes merged upstream within days: one for a bug found on QNX in COVESA dlt-daemon, one
  in AFL++ for a bug the port exposed. And AFL++'s own checks passing on QNX.

### What we learned
How QNX's resource-manager library receives, reloads and replies to messages; why a driver
being an ordinary process makes it fuzzable; and how AFL++'s fork server and persistent mode
behave on a microkernel.

### What's next
- Get the AFL++ QNX support (#2967) merged, then the qnx-ports build files out of draft.
- Run on aarch64 hardware (it builds; we had no aarch64 target).
- Cover what is listed as not covered: combined messages, several clients at once, directory
  and mount managers.
- Find out why persistent mode leaves a stopped process behind, so the watchdog is not needed.

## Built with
c, python, qnx, qnx-sdp-8.0, qcc, aflplusplus, addresssanitizer, gcc-plugin, qemu, wsl, bash, claude-code

## Links
- Code: https://github.com/alandevagent/aflplusplus-qnx (AGPL-3.0-or-later, the same as AFL++). A new repository, created during the
  submission period (first commit December 10, 2026); not a fork: AFL++ is fetched at a pinned
  tag and patched by the build script.
- Upstream project (the form's field for this category):
  https://github.com/AFLplusplus/AFLplusplus
- Pull requests (the form's field):
  - AFL++ QNX support (in review): https://github.com/AFLplusplus/AFLplusplus/pull/2967
  - AFL++ `unlink(NULL)` fix (merged 2026-12-14): https://github.com/AFLplusplus/AFLplusplus/pull/2966
  - COVESA dlt-daemon fix (merged 2026-12-14): https://github.com/COVESA/dlt-daemon/pull/935

  Their texts are in `upstream/`. Build files for qnx-ports/build-files are prepared, not sent.
- Codelab (the form's Best Codelab field):
  https://github.com/alandevagent/aflplusplus-qnx/blob/main/docs/codelab/fuzz-qnx-aflplusplus/fuzz-qnx-aflplusplus.md
- Video: VIDEO_URL
- Build and run instructions: the README's "Status" and "Use it" sections name QNX SDP 8.0,
  the target (QNX 8.0.0 x86_64 in QEMU) and the toolchain (`qcc`, GCC 12.2 from the SDP).

## How this entry differs from our other entry
This entry is a port of AFL++ and new sanitizer tooling for resource managers (C, patches,
build files). qtk (https://github.com/alandevagent/qtk) is a separate host-side command-line
tool in Python for everyday work with a QNX target (run, logs, coverage, leak checks). qtk can
start this fuzzer for one program (`qtk fuzz`), and the two repositories share one small
script that starts the QEMU machine (`scripts/qnxvm.sh`); nothing else is common.

## Note on QNX results
All results above are about software we fuzzed (our examples and open-source code). We
publish no performance or functional evaluations of QNX itself.
