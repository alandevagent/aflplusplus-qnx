#!/usr/bin/env bash
# dev-can-linux: a third-party CAN bus driver for QNX (github.com/Deniz-Eren/dev-can-linux,
# GPL-2.0), fetched at a fixed commit and built from unmodified sources, twice:
#   dev-can-linux        as its own CMake project builds it
#   dev-can-linux.rmsan  with ASan and rmsan's message-bounds check linked in (resmgr/rmsan.h)
# and its own driver tests (GoogleTest), which are the client workload for check.sh.
# Nothing of the driver is kept in this repository.
#
#   targets/dev-can-linux/build.sh [x86_64]
set -euo pipefail
VARIANT=${1:-x86_64}
[ "$VARIANT" = x86_64 ] || { echo "error: only x86_64 is set up for this target" >&2; exit 2; }
[ -n "${QNX_TARGET:-}" ] || { echo "error: source qnxsdp-env.sh first" >&2; exit 2; }
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
R=$ROOT/resmgr
WORK=${WORK:-$HOME/.cache/aflplusplus-qnx}
SRC=$WORK/src/dev-can-linux
GTEST=$WORK/src/googletest
OUT=$ROOT/out/qnx-$VARIANT/targets/dev-can-linux
COMMIT=f120bdb001e289b3335bdefe37acab945fabcd99
GTEST_TAG=v1.14.0

if [ ! -d "$SRC/.git" ]; then
  git init -q "$SRC" && git -C "$SRC" remote add origin https://github.com/Deniz-Eren/dev-can-linux
fi
if [ "$(git -C "$SRC" rev-parse -q --verify HEAD 2>/dev/null)" != "$COMMIT" ]; then
  git -C "$SRC" fetch -q --depth 1 origin "$COMMIT" && git -C "$SRC" checkout -q --force FETCH_HEAD
fi
git -C "$SRC" submodule -q update --init --depth 1   # its CMake toolchain files
[ -d "$GTEST/.git" ] || git clone -q --depth 1 --branch "$GTEST_TAG" https://github.com/google/googletest "$GTEST"
TOOLCHAIN=$SRC/workspace/cmake/Toolchain/qnx800-x86_64.toolchain.cmake
B=$WORK/build/dev-can-linux && mkdir -p "$B" "$OUT/tests"

# GoogleTest for QNX, for the driver's tests
if [ ! -f "$B/gtest/lib/libgtest.a" ]; then
  cmake -S "$GTEST" -B "$B/gtest-build" -DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN" -DCMAKE_BUILD_TYPE=Release \
    -DBUILD_GMOCK=OFF -DCMAKE_INSTALL_PREFIX="$B/gtest" -DCMAKE_CXX_FLAGS=-D_QNX_SOURCE > "$B/gtest.log" 2>&1
  cmake --build "$B/gtest-build" -j"$(nproc)" >> "$B/gtest.log" 2>&1
  cmake --install "$B/gtest-build" >> "$B/gtest.log" 2>&1
fi

# 1. The driver and its tests, as the project builds them
cmake -S "$SRC" -B "$B/plain" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON \
  -DCMAKE_PREFIX_PATH="$B/gtest" \
  -DCMAKE_FIND_ROOT_PATH="$B/gtest;$QNX_TARGET/usr;$QNX_TARGET/x86_64;$QNX_TARGET/x86_64/usr" > "$B/plain.log" 2>&1
cmake --build "$B/plain" -j"$(nproc)" >> "$B/plain.log" 2>&1
cp "$B/plain/dev-can-linux" "$OUT/"
cp "$B"/plain/tests/driver/*/driver-*-tests "$OUT/tests/"

# 2. The same sources with rmsan: its three objects and linker flags, nothing else
O=$B/rmsan-obj && mkdir -p "$O"
for f in "$R/rmsan.c" "$R/rmsan_hook.c" "$ROOT/targets/asan-tsd-shim.c"; do
  qcc -Vgcc_nto"$VARIANT" -c -g -O1 -fsanitize=address -fsanitize-recover=address -I"$R" "$f" -o "$O/$(basename "$f" .c).o"
done
# (CMake's compiler check links a program without rmsan's objects, which the wrap flags
# then miss: it is skipped.)
cmake -S "$SRC" -B "$B/rmsan" -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=OFF \
  -DCMAKE_C_COMPILER_WORKS=1 -DCMAKE_CXX_COMPILER_WORKS=1 \
  -DCMAKE_C_FLAGS="-g -O1 -fsanitize=address -fsanitize-recover=address" \
  -DCMAKE_EXE_LINKER_FLAGS="$(cat "$R/rmsan.ldflags" "$R/rmsan-hook.ldflags" | tr '\n' ' ') -lasan" \
  -DCMAKE_C_STANDARD_LIBRARIES="$O/rmsan.o $O/rmsan_hook.o $O/asan-tsd-shim.o -lasan" > "$B/rmsan.log" 2>&1
rm -f "$B/rmsan/dev-can-linux"   # CMake does not know rmsan's objects: link again every time
cmake --build "$B/rmsan" -j"$(nproc)" --target dev-can-linux >> "$B/rmsan.log" 2>&1
cp "$B/rmsan/dev-can-linux" "$OUT/dev-can-linux.rmsan"
echo "built $OUT/dev-can-linux, dev-can-linux.rmsan and $(ls "$OUT/tests" | wc -l) test programs"
