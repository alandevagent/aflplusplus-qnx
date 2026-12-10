# Fuzzing a QNX resource manager

On QNX, drivers, filesystems and services are resource managers: ordinary processes
that receive `open`, `read`, `write` and `devctl` requests as messages. They parse
whatever their clients send, so they are worth fuzzing, and because they are ordinary
processes they can be fuzzed with full coverage and AddressSanitizer.

`rmfuzz` does this in one process. The fuzzing process registers the resource manager's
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
3. Build `rmfuzz.c` as the harness, with your resource manager's sources, using
   `afl-qcc -fsanitize=fuzzer` (with `AFL_USE_ASAN=1` for an ASan build).

The example [example/fuzz_ringdev.c](example/fuzz_ringdev.c) is all of step 2 for the
example resource manager, and [targets/ringdev/build.sh](../targets/ringdev/build.sh) is
step 3.

The fuzzing process must run as root (or with the ability to attach paths), as the
resource manager itself would. Run `RMFUZZ_DEBUG=1 ./fuzz_x input` to see each call an
input makes and its result.

## Input format

A sequence of operations on up to four file descriptors: open, close, write, read,
lseek, and devctl with a known or any command number and data. Lengths and numbers are
little-endian, and data is zero-filled when the input ends early, so every byte string
is a valid input. The exact layout is at the top of [rmfuzz.c](rmfuzz.c).

## The example: ringdev

[example/ringdev.c](example/ringdev.c) is a small resource manager that stores what is
written to it and gives it back on read, with devctl commands to resize the store, read
statistics, set a label and clear it. It has three bugs on purpose, of kinds common in
real resource managers:

1. `write`: an off-by-one capacity check writes one byte past the store.
2. `DCMD_RING_RESIZE`: shrinking keeps the old length, so a later `read` returns bytes
   from past the end of the store.
3. `DCMD_RING_TAG`: trusts the client's byte count and copies it into a 16-byte label.

`-DRINGDEV_FIXED` builds the corrected code (`targets/ringdev-fixed`).

```sh
source ~/qnx800/qnxsdp-env.sh
targets/ringdev/build.sh x86_64 && targets/ringdev-fixed/build.sh x86_64
./run-target.sh ringdev qnxvm 600 asan
./triage.sh ringdev qnxvm out/qnx-x86_64/results/ringdev-asan/crashes asan
./run-target.sh ringdev-fixed qnxvm 600 asan
```

`ringdev` also runs on its own: `./ringdev &`, then `echo hello > /dev/ring; cat /dev/ring`.

On our QEMU x86_64 target (QNX 8.0), two 10-minute ASan campaigns gave:

| Build | Crashes | Found |
|---|---|---|
| `ringdev` | 22, first after 2 s | bug 3 (21 crashes: label overflow, and reading past the received message), bug 1 (1) |
| `ringdev-fixed` | 0 | — |

Bug 2 needs a write, a shrinking resize and a read in that order and was not reached in 10
minutes.

## Two things that had to be solved on QNX

- **The dispatch thread only lives during an input.** AFL++'s persistent mode stops the
  fuzzed process with SIGSTOP after each input. With the dispatch thread alive at that
  moment, afl-fuzz lost track of the stopped process and forked a new one for every
  input. rmfuzz starts the thread for each input and cancels it afterwards.
- **ASan builds link [targets/asan-tsd-shim.c](../targets/asan-tsd-shim.c)**, a toolchain
  compatibility workaround that ASan builds of resource managers needed in our setup.
