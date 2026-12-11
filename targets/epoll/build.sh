#!/usr/bin/env bash
# QNX's open-source epoll service (github.com/qnx-ports/epoll, Apache-2.0), a resource
# manager that runs as a thread in its client's process. Its two sources are fetched at a
# fixed commit and compiled unmodified, with rmsan linked in (resmgr/rmsan.h, rmsan_hook.c):
# fuzz_epoll.c drives it through epoll_create1/epoll_ctl/epoll_wait and raw messages.
# Nothing of the service is kept in this repository.
NAME=epoll
REPO=https://github.com/qnx-ports/epoll
COMMIT=aea458535243e44627b85b915ccbb658a396e4fb
source "$(dirname "$0")/../common.sh"

R=$ROOT/resmgr
afl_build c fuzz_epoll "$HERE/fuzz_epoll.c" "$SRC/epoll.c" "$SRC/epoll-mgr.c" \
  "$R/rmsan.c" "$R/rmsan_hook.c" -I"$SRC" -I"$SRC/public" -I"$R" -fsanitize-recover=address \
  $(cat "$R/rmsan.ldflags" "$R/rmsan-hook.ldflags")

# rmsan needs ASan to carry on after a write it allows; run-target.sh adds this for afl-fuzz
echo halt_on_error=0 > "$OUT/asan-options"

# Seeds, in the input format of fuzz_epoll.c
s=$OUT/seeds
printf '\x00\x00\x01\x00\x01\x00\x01\x00\x00\x00\x04\x00\x03\x00\x08\x00' > "$s/add-write-wait"
printf '\x00\x00\x01\x00\x01\x02\x01\x00\x00\x00\x03\x00\x04\x03\x0a\x00' > "$s/park"
printf '\x00\x00\x01\x00\x01\x00\x01\x00\x00\x00\x01\x00\x03\x00\x05\x00\x00\x00\x02\x00\x02\x00' > "$s/add-mod-del"
printf '\x00\x00\x08\x00\x01\x09\x00\x0a\x00' > "$s/poll-dup"
printf '\x00\x00\x07\x00\x20\x01\x01\x00\x00\x00\xe8\x03\x00\x00\x01\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00' > "$s/raw-ctl"
printf '\x00\x00\x07\x00\x10\x02\x04\x00\x00\x00\x00\x00\x00\x00' > "$s/raw-wait"
