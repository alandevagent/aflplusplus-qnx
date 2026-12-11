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

This is the DLT v2 copy of the code that #931 fixes in `dlt_message_argument_print()`. This PR
adds the same check to the v2 function and does not touch the v1 one, so the two do not
conflict.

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

- With the fix, every input the fuzzer had saved for this report runs clean under
  AddressSanitizer.
- The fuzzing ran on a QNX 8.0 x86_64 target (QEMU) with the harness in
  https://github.com/alandevagent/aflplusplus-qnx (`targets/dlt-daemon-upstream/`). I can share a reproducing
  input privately if that helps; it is not attached here.

The change was prepared with Claude Code and checked as described above.

🤖 Generated with [Claude Code](https://claude.com/claude-code)
