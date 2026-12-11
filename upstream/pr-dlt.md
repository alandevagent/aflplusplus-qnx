<!-- Pull request to COVESA/dlt-daemon, base branch: master. Title:
     fix(dlt_common): bounds-check 64-bit argument before read in dlt_message_argument_print_v2 -->

## What

`dlt_message_argument_print_v2()` reads up to 4 bytes past the end of the payload when it
prints a 64-bit unsigned argument as hex and fewer than 8 bytes are left. The branch advances
the pointer by 4 and then calls `DLT_MSG_READ_VALUE(..., uint32_t)`, which only checks that 4
bytes remain:

```c
if (DLT_TYLE_64BIT == (type_info & DLT_TYPE_INFO_TYLE)) {
    *ptr += 4;
    DLT_MSG_READ_VALUE(value32u, *ptr, *datalength, uint32_t);
```

This is the DLT v2 copy of the code that #931 fixes in `dlt_message_argument_print()`. The
review of #931 asked for the same check in the v2 function; this PR adds it there, in the same
form, and does not touch the v1 function, so the two do not conflict. If #931 is updated to
cover v2 as well, this one can simply be closed.

## How it was found

By fuzzing `dlt_message_read_v2()` followed by `dlt_message_header_v2()` and
`dlt_message_payload_v2()` with AFL++ and AddressSanitizer, on master at 16ddc26, starting from
`tests/testfile-v2.dlt`. AddressSanitizer reports:

```
ERROR: AddressSanitizer: heap-buffer-overflow
READ of size 4
    #0 dlt_message_argument_print_v2  src/shared/dlt_common.c:5460
    #1 dlt_message_payload_v2         src/shared/dlt_common.c:1700
0 bytes to the right of 58-byte region allocated in dlt_message_read_v2 (dlt_common.c:2076)
```

The path is the one `dlt-receive-v2` and `dlt-convert-v2` take when they turn a received
verbose message into text.

## Testing

- Built and tested as the CMake workflow does (`-DCMAKE_BUILD_TYPE=Release
  -DWITH_DLT_COVERAGE=ON -DBUILD_GMOCK=OFF`, then `ctest`) on Ubuntu 24.04 with GCC 13: no
  compiler warnings, and 20 of 20 tests pass, the same as on master.
- Called the function with a 64-bit hex argument and 0 to 16 payload bytes left, under
  AddressSanitizer: with fewer than 8 bytes it returns `DLT_RETURN_ERROR`; with 8 or more it
  prints the same text and consumes 8 bytes, as before.
- The two added lines need no change under `clang-format-14` with the repository's
  `.clang-format`.
- With the fix, every input the fuzzer had saved for this report (24) runs clean under
  AddressSanitizer; without it, 11 of them give the report above.
- The fuzzing ran on a QNX 8.0 x86_64 target (QEMU) with the harness in
  https://github.com/alandevagent/aflplusplus-qnx (`targets/dlt-daemon-upstream/`). I can share a reproducing
  input privately if that helps; it is not attached here.

The change was prepared with Claude Code and checked as described above.

🤖 Generated with [Claude Code](https://claude.com/claude-code)
