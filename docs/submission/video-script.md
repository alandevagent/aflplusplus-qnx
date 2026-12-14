# Video script — AFL++ for QNX (under 3 minutes)

Recorded from `scripts/demo.sh` with `DEMO_PAUSE=3`, in a terminal at 110 columns, plus the
HTML report in a browser. Do not show AFL++'s status screen (it prints execution speed);
`afl-qnx` runs the fuzzer without it. Narration in quotes.

The fuzzing steps take longer than their slots (step 1 about 1.5 minutes, step 3 about
3 minutes): cut the waits in editing, keep the command and its summary, and say on screen
"(waiting cut)".

| Time | Screen | Narration |
|---|---|---|
| 0:00 | Opening card: the name, "Finds bugs in C code and drivers on QNX 8.0, automatically", and three boxes (makes inputs, runs your code, reports crashes); then three real findings from the driver example | "AFL++ for QNX finds bugs in C code and drivers on QNX 8.0, automatically. It is a fuzzer: it runs the code again and again with inputs it generates, and reports each crash with its source line. Here it finds the bugs planted in this QNX driver." (In the published video the rows below start about 20 seconds later than listed.) |
| 0:00 | Title card: "AFL++ for QNX: fuzz resource managers on the QNX target" | "On QNX, drivers are ordinary processes that parse whatever their clients send. QNX's own security guide says a message's length field cannot be trusted. AFL++, a widely used fuzzer, had no QNX support." |
| 0:15 | `ssh qnxvm uname -a` (demo step 0) | "This is a QNX 8.0 target in QEMU. Everything you will see runs on it." |
| 0:20 | demo step 1: `./afl-qnx fuzz records --time 60`, then the summary | "One command builds a C library with QNX's compiler and AFL++'s instrumentation, fuzzes it on the target under AddressSanitizer, and points to the line: a one-byte heap overflow at records.c line 29." |
| 0:45 | `docs/architecture.svg` | "How it works: we compile on the host with qcc; the fuzzer runs on QNX. For a resource manager, the driver's own handlers run inside the fuzzed process, and every input becomes real kernel messages." |
| 1:00 | demo step 2: `resmgr-check` with `ringdev.asan`, then with `ringdev.rmsan` | "Here is a bug that does not crash. The client claims more bytes than it sends; the driver trusts the claim and reads leftovers of earlier messages. AddressSanitizer alone says nothing. With rmsan linked in, no source change, the same client gets a report: read of 4 bytes at offset 16, of a message of which the client sent only 16." |
| 1:35 | demo step 3: `./afl-qnx fuzz ringdev --time 120 --fresh`, the summary with "reachable without root" | "The fuzzer finds it by itself, and other planted bugs too, through writes, devctls, pulses and timeouts. Then each finding is sent again from outside, as root and as an ordinary user: reachable without root, yes or no." |
| 2:05 | the HTML report in a browser: one finding with its source snippet and reproducer | "The report: each finding with its source line, stack, a minimised reproducer and the command to replay it." |
| 2:20 | the `(exit status 1)` that ends step 3, then demo step 4: `junit.xml` | "For CI, a JUnit file and a failing exit status." |
| 2:30 | `upstream/` folder listing; README "What it found" table | "It already worked on real code: a third-party CAN driver ran its own tests under rmsan with no report, once we had fixed an rmsan bug that driver showed us, and a read past the payload in COVESA's DLT daemon, found on QNX, has a two-line fix ready. The QNX support is ready as pull requests to AFL++." |
| 2:50 | Repository URL and codelab link | "Code, codelab and build files are open source. Links below." |

What the rules ask of the video: under three minutes, showing the project running on its
target, uploaded to YouTube as **Public**, in English, with no music and no third-party trademarks or logos (show the
HTML report with the browser in full-screen mode, F11).

Checks before recording: `./afl-qnx fuzz` lists the targets; the VM has 6 GB free
(`pidin info`); run the demo once off camera so the build is cached.
