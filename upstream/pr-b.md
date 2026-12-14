## Please give basic information

**Type of PR**: Feature
**Purpose of this PR**: Let AFL++ build for and run on QNX 8.0, the real-time OS used in cars, medical devices and industrial control.
- `afl-cc` and the GCC plugin run on a Linux host and compile targets with QNX's `qcc`.
- `afl-fuzz`, `afl-showmap`, `afl-tmin`, `afl-analyze` and `afl-cmin` are cross-compiled and run on the QNX target.

**I have tested the changes**: yes, on Linux and on a QNX 8.0 x86_64 target (details below).

## What changes

Each commit is small, and none changes behaviour on other systems.

1. **`GNUmakefile`:** `make SYS=QNX ARCH=<cpu> CC="qcc -V<variant>"` cross-compiles the tools.
   - QNX has no SysV shared memory, so the build uses the existing `USEMMAP` (`shm_open`) path.
   - `libsocket` is linked for the statsd code.
2. **Portability:** QNX lacks three things the code assumes. Each spot falls back to code AFL++ already has for other systems.
   - No `<endian.h>`: `afl-performance.c` uses `__BYTE_ORDER__`.
   - No `d_type` in `struct dirent`: `afl-fuzz-init.c` and `afl-cmin.c` use the existing `stat()` path when `DT_REG` is undefined.
   - No `syscall()`: `afl-compiler-rt.o.c` probes with `write()`, as on OpenBSD.
3. **`afl-cc`:** it runs on the build host, so its `#ifdef`s describe Linux, not the target. It now recognises QNX's compilers by name (`qcc`, `q++`, `nto*-gcc`, `*-nto-qnx*-gcc`) and leaves out `-ldl`, because QNX has `dlsym()` in libc and no libdl.
4. **`afl-cc`, sanitizers:** `qcc` compiles `-fsanitize=address/undefined` but does not link the runtimes. For QNX targets, `afl-cc` adds `-lasan` and `-lubsan` when ASan or UBSan is requested.
   A second commit also adds `-lubsan` when `-fsanitize=` names a single UBSan check (such as `signed-integer-overflow`); `have_ubsan` stays as it is, so other platforms are unchanged.
5. **`docs/INSTALL.md`:** a "QNX 8.0" section with the build commands and how to run ASan builds on the target (`on -ad` to turn ASLR off).

The GCC plugin needs no change. It builds with the host's `g++` against the plugin headers that ship with QNX's GCC 12.2.

## Testing

- **Linux (Ubuntu 24.04, gcc 13.3, LLVM 18):** `make all`, then `test-basic.sh`, `test-llvm.sh` and `test-gcc-plugin.sh` print the same result lines as `dev` (`1da0d4aa`) without this PR: 66 passing checks. One check, "gcc_plugin denylist glob matching", fails in our setup on `dev` itself, with and without this PR.
- **QNX 8.0.0 x86_64 (QEMU, SDP 8.0, GCC 12.2):** AFL++'s own checks from `test-basic.sh` and `test-gcc-plugin.sh`, compiled on the host and run on the target, with the `unlink(NULL)` fix applied (a separate pull request, "afl-tmin, afl-analyze: do not unlink(NULL) at exit"). Result: 18 passed, 0 failed, 2 skipped, with no core files left on the target.
  - The two skipped checks are `afl-cmin.py` and `afl-cmin.bash`: the QNX image has no Python or bash.
- **aarch64le:** builds; not run, because we had no aarch64 QNX target.
- **Beyond the test scripts:** we have fuzzed libraries and QNX resource managers on the target with ASan using this build. The scripts and results are at https://github.com/alandevagent/aflplusplus-qnx.
- **Format:** `.custom-format.py` (clang-format 18) leaves every changed file unchanged.

## Known issue, not addressed here

In our test setup (ASan builds on a QEMU target, persistent mode) a fuzzed process sometimes stayed stopped after afl-fuzz recorded a timeout. Each such ASan process held about 1.8 GB, and after a few the fork server's `fork()` failed and the session stopped with "Unable to request new process from fork server". With `AFL_FUZZER_LOOPCOUNT=1` it did not happen. We have not found why the stopped process is left behind, so this PR does not work around it.

The changes were prepared with Claude Code and tested by hand as described above.
