## Please give basic information

**Type of PR**: Bugfix
**Purpose of this PR**: `afl-tmin` and `afl-analyze` can call `unlink(NULL)` from their exit handlers. This PR adds the missing NULL checks.
**I have tested the changes**: yes

## The bug

- **`afl-tmin`:** at the end of `main()` it frees `out_file` and sets it to `NULL`, but leaves `remove_out_file` set. Its `atexit` handler then calls `unlink(NULL)`.
- **`afl-analyze`:** its handler does the same when the program exits before `fsrv.out_file` is set, for example on a usage error.

`unlink(NULL)` is undefined behaviour, so what happens depends on the C library: the call can fail quietly, or fault. On our QNX 8.0 target `afl-tmin` ended with SIGSEGV after every successful run and left a core file.

We found this while porting AFL++ to QNX (see the follow-up PR). The fix is one condition in each handler:

```c
if (remove_out_file && out_file) unlink(out_file);   /* afl-tmin.c */
if (fsrv.out_file) unlink(fsrv.out_file);            /* afl-analyze.c */
```

## Testing

- **Linux (Ubuntu 24.04, gcc 13.3, LLVM 18):** `test-basic.sh`, `test-llvm.sh` and `test-gcc-plugin.sh` print the same result lines as `dev` (`1da0d4aa`) without this change: 66 passing checks. One check, "gcc_plugin denylist glob matching", fails in our setup on `dev` itself, with and without this change.
- **QNX 8.0 x86_64 (QEMU):** the `afl-tmin` check from `test-basic.sh` passes and no core file is left on the target. Without the fix, every run left a core.
- **Format:** `.custom-format.py` (clang-format 18) leaves both files unchanged.

The changes were prepared with Claude Code and tested by hand as described above.
