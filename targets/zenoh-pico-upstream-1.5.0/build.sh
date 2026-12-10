#!/usr/bin/env bash
# Upstream Eclipse zenoh-pico at its 1.5.0 release; see targets/zenoh-pico-upstream/build.sh.
ZP_TAG=1.5.0 exec "$(dirname "$0")/../zenoh-pico-upstream/build.sh" "$@"
