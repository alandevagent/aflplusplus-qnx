#!/usr/bin/env bash
# ringdev with its planted bugs fixed: the same campaign should find nothing.
RINGDEV_NAME=ringdev-fixed RINGDEV_FIXED=1 exec "$(dirname "$0")/../ringdev/build.sh" "$@"
