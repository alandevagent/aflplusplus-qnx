# Fuzzing a QNX resource manager

On QNX, drivers, filesystems and services are resource managers: ordinary processes
that receive `open`, `read`, `write` and `devctl` requests as messages. They parse
whatever their clients send, so they are worth fuzzing, and because they are ordinary
processes they can be fuzzed with full coverage and AddressSanitizer.

Two tools here: `rmfuzz` fuzzes a resource manager, and `rmsan` catches a kind of bug in
one that neither a crash nor plain ASan shows (it works with the fuzzer and without).
What can go wrong in a resource manager, and which of the two finds it, is in
[docs/resmgr-bug-classes.md](../docs/resmgr-bug-classes.md).

`rmfuzz` does its work in one process. The fuzzing process registers the resource manager's
path, serves it from a dispatch thread, and turns each input into a sequence of calls on
that path. Every call goes through the kernel as a real message and is handled by the
resource manager's own handlers, so AFL++ sees their coverage and ASan checks them.

## Use it with your resource manager

1. Split registration from your `main()`: a function that calls `resmgr_attach()` for a
   path and takes extra flags to add to its flags. rmfuzz passes `_RESMGR_FLAG_SELF`:
   without it, QNX does not resolve a process's own paths for it.
2. Describe it in one `struct rmfuzz_target` (see [rmfuzz.h](rmfuzz.h)): the attach
   function, optionally a reset function that puts the device back in its initial state
   before each input, and the devctl commands it understands.
3. Build `rmfuzz.c` as the harness, with `rmsan.c` and your resource manager's sources,
   using `afl-qcc -fsanitize=fuzzer -fsanitize-recover=address` (with `AFL_USE_ASAN=1` for
   an ASan build) and the linker flags in `rmsan.ldflags` plus `-Wl,--wrap=pulse_attach`.
4. Run afl-fuzz with `halt_on_error=0` in `ASAN_OPTIONS`: rmsan needs ASan to carry on after
   a write it allows. `afl-qnx fuzz <target>` does, for targets whose build writes an
   `asan-options` file, and then groups, minimises and reports what was found.

The example [example/fuzz_ringdev.c](example/fuzz_ringdev.c) is all of step 2 for the
example resource manager, and [targets/ringdev/build.sh](../targets/ringdev/build.sh) is
step 3.

The fuzzing process must run as root (or with the ability to attach paths), as the
resource manager itself would. Run `RMFUZZ_DEBUG=1 ./fuzz_x input` to see each call an
input makes and its result.

## Input format

A sequence of operations on up to four file descriptors. Format 1: open, close, write,
read, lseek, and devctl with a known or any command number and data. Format 2 adds what
libc's calls never produce: a write or devctl whose header claims more data than is sent,
an `_IO_MSG`, `ionotify()`, a pulse with any code the driver attached with
`pulse_attach()`, `pread`/`pwrite`, and `O_NONBLOCK`. Lengths and numbers are
little-endian, and data is zero-filled when the input ends early, so every byte string is
a valid input. The exact layout is at the top of [rmfuzz.c](rmfuzz.c).

Every call gives up after 10 ms. A driver that parks its clients (a blocking read) can be
fuzzed that way, its unblock handler runs, and a driver that never answers the unblock
request shows up as a hang.

## rmsan: reads past what the client sent

A handler's receive buffer is larger than the message in it. A handler that takes a length
from the message header and reads that many bytes, without comparing it with what arrived,
reads leftovers of earlier messages. Nothing crashes and plain ASan is silent, because the
read stays inside the buffer.

[rmsan.c](rmsan.c) marks the bytes the client did not send as poisoned for ASan while a
handler runs. A read of them by the resource manager's own code stops the program:

```
rmsan: read of 4 byte(s) at offset 16 of a message of which the client sent only 16 byte(s)
==403992597==ERROR: AddressSanitizer: use-after-poison on address 0x00000ac03338 ...
READ of size 4 at 0x00000ac03338 thread T0
```

Writes are allowed (handlers build replies in the same buffer), and so is data fetched
with `MsgRead()` or `resmgr_msgread()`. rmfuzz checks every message this way.

### On a resource manager you do not want to change

Link [rmsan.c](rmsan.c) and [rmsan_hook.c](rmsan_hook.c) into it and run it as usual, with
its ordinary clients and tests:

```sh
qcc -Vgcc_ntox86_64 -g -O1 -fsanitize=address -fsanitize-recover=address \
  your_resmgr.c resmgr/rmsan.c resmgr/rmsan_hook.c targets/asan-tsd-shim.c \
  $(cat resmgr/rmsan.ldflags resmgr/rmsan-hook.ldflags) -lasan -o your_resmgr.rmsan
# on the target (ASan on QNX needs address-space randomisation off, and its library):
LD_LIBRARY_PATH=/tmp/lib on -ad ./your_resmgr.rmsan
```

The linker flags send its calls to `dispatch_handler()`, `resmgr_handler()`, `MsgRead()`
and friends through rmsan. `RMSAN_KEEP_GOING=1` reports every such read and carries on;
`RMSAN_LOG=<file>` sends the reports to a file, for a resource manager that runs as a daemon
and has closed stderr. `afl-qnx resmgr-link` prints these flags and `afl-qnx resmgr-check`
does the run on the target and groups what was reported.
What it covers and what it does not is in
[docs/resmgr-bug-classes.md](../docs/resmgr-bug-classes.md).

## Who can reach a finding

In the fuzzing process the client is root, so every permission check a driver makes passes.
Whether a finding needs root or is open to any user is the first thing the driver's owner
will ask. With `RMFUZZ_REPLAY=<path>` the same fuzz program is only a client: it sends an
input's operations to a driver that was started in the normal way and is registered at
`<path>`, as whatever user runs it:

```sh
on -ad ./ringdev.rmsan /dev/ring &                                   # the driver, as root
RMFUZZ_REPLAY=/dev/ring on -u qnxuser ./fuzz_ringdev.plain finding.bin   # the input, as a user
```

`afl-qnx fuzz` does this for every finding of a target whose build writes a `standalone`
file (how to start the driver on its own), once as root and once as an ordinary user. The
report then says, for each finding, **reachable without root**: *yes*, *no* (shown only when
root sends it, or the user cannot open the device) or *not shown from outside*. Pulses are
left out of such a replay, because only a driver's own timers and interrupt sources send
them; a finding that needs one is *not shown from outside*.

## The example: ringdev

[example/ringdev.c](example/ringdev.c) is a small resource manager that stores what is
written to it and gives it back on read. devctl commands resize the store, read
statistics, set a label, clear it and wait for data; an `_IO_MSG` peeks at stored bytes;
an optional timer drops old bytes. It has seven bugs on purpose, one for each way in:

| # | Where | What | Reported by |
|---|---|---|---|
| 1 | `write` | an off-by-one capacity check writes one byte past the store | ASan |
| 2 | `DCMD_RING_RESIZE` | shrinking keeps the old length, so a later `read` goes past the store | ASan |
| 3 | `DCMD_RING_TAG` | trusts the client's byte count and copies it into a 16-byte label | ASan |
| 4 | `DCMD_RING_RESIZE` | checks the claimed byte count, not what was sent | rmsan only |
| 5 | expiry pulse | drops more bytes than are stored | ASan, through a pulse |
| 6 | `DCMD_RING_WAIT` | a client that gives up waiting stays on the list of waiters after its record is freed | ASan, through the 10 ms timeout |
| 7 | peek `_IO_MSG` | `offset + count` wraps around; the message's own length is not checked | ASan; rmsan |

`-DRINGDEV_FIXED` builds the corrected code (`targets/ringdev-fixed`).

```sh
./afl-qnx fuzz ringdev               # 5 minutes, then the report; exit status 1: findings
./afl-qnx fuzz ringdev-fixed         # the corrected driver; exit status 0
source ~/qnx800/qnxsdp-env.sh
resmgr/test.sh qnxvm                 # one input per bug: all reported, corrected driver clean
```

`ringdev` also runs on its own: `./ringdev &`, then `echo hello > /dev/ring; cat /dev/ring`,
or `./ringclient normal`. `./ringclient short` sends the message of bug 4: `ringdev` and
`ringdev.asan` take leftover bytes for the new capacity and report nothing;
`ringdev.rmsan` reports the read.

### What we saw on our QEMU target

- `resmgr/test.sh`: one input for each planted bug. All seven are reported at their source
  lines, bug 4 only by rmsan (the build without it runs the same input to the end); the
  corrected driver runs all of them clean; an ordinary client raises nothing.
- A 5-minute campaign (`./run-target.sh ringdev qnxvm 300 asan`, starting from ten short
  seeds that do nothing wrong) reported bugs 1, 3, 4, 5 and 6:

  ```
  heap-buffer-overflow WRITE                   io_write@ringdev.c:95
  global-buffer-overflow WRITE                 io_devctl@ringdev.c:169
  heap-buffer-overflow READ                    io_devctl@ringdev.c:169
  read-past-received-message (rmsan) READ      io_devctl@ringdev.c:169
  read-past-received-message (rmsan) READ      io_devctl@ringdev.c:146
  negative-size-param                          on_expire@ringdev.c:235
  heap-use-after-free READ                     wake_waiters@ringdev.c:63
  ```

  Another 5-minute campaign also reported bug 7 (at `io_msg`, lines 217 and 222). Neither
  reached bug 2, which needs a shrinking resize followed by a long read. Two of the saved
  inputs ran clean when replayed alone.
- The same campaign on `ringdev-fixed`: nothing saved.

## Two things that had to be solved on QNX

- **The dispatch thread only lives during an input.** AFL++'s persistent mode stops the
  fuzzed process with SIGSTOP after each input. With the dispatch thread alive at that
  moment, afl-fuzz lost track of the stopped process and forked a new one for every
  input. rmfuzz starts the thread for each input and cancels it afterwards.
- **ASan builds link [targets/asan-tsd-shim.c](../targets/asan-tsd-shim.c)**, a toolchain
  compatibility workaround that ASan builds of resource managers needed in our setup.
