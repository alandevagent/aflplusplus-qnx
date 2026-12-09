#!/bin/sh
# Build AFL++ for QNX 8.0: the fuzzer and its tools for the target, and the
# compiler wrapper (afl-qcc / afl-q++) with the GCC plugin for the host.
#
#   source ~/qnx800/qnxsdp-env.sh
#   ./build.sh x86_64        # or: ./build.sh aarch64le
#
# Result in out/qnx-<variant>/:
#   host/bin/afl-qcc, afl-q++      compile and instrument with QNX's qcc/q++
#   host/lib/afl/                  GCC plugins and the runtime they link
#   target/bin/afl-fuzz, ...       copy these to the QNX target
#
# Environment: WORK (build tree, default ~/.cache/aflplusplus-qnx),
# OUT (default out/qnx-<variant> next to this script), JOBS.
set -eu

UPSTREAM=https://github.com/AFLplusplus/AFLplusplus.git
TAG=v5.03c
COMMIT=dbaf11913c1b2702dee5b4d3dcfffd52f1defe50

VARIANT=${1:-x86_64}
case $VARIANT in
  x86_64)    QCC_TARGET=gcc_ntox86_64;    NTO=ntox86_64;  ARCH=x86_64 ;;
  aarch64le) QCC_TARGET=gcc_ntoaarch64le; NTO=ntoaarch64; ARCH=aarch64 ;;
  *) echo "usage: $0 [x86_64|aarch64le]" >&2; exit 2 ;;
esac
NTO_GCC=$NTO-gcc
NTO_AR=$NTO-ar

if [ -z "${QNX_TARGET:-}" ] || ! command -v qcc >/dev/null 2>&1; then
  echo "error: the QNX SDP 8.0 environment is not set; run: source <sdp>/qnxsdp-env.sh" >&2
  exit 2
fi
for tool in git make gcc g++ "$NTO_GCC" "$NTO_AR"; do
  command -v "$tool" >/dev/null 2>&1 || { echo "error: '$tool' not found" >&2; exit 2; }
done

HERE=$(cd "$(dirname "$0")" && pwd)
WORK=${WORK:-${XDG_CACHE_HOME:-$HOME/.cache}/aflplusplus-qnx}
OUT=${OUT:-$HERE/out/qnx-$VARIANT}
JOBS=${JOBS:-$(nproc 2>/dev/null || echo 4)}
SRC=$WORK/AFLplusplus-$TAG

say() { printf '\n==> %s\n' "$*"; }

# 1. Upstream source, pinned to a commit.
if [ ! -d "$SRC" ]; then
  say "Fetching AFL++ $TAG"
  mkdir -p "$WORK"
  tmp=$(mktemp -d "$WORK/fetch.XXXXXX")
  git clone --quiet --depth 1 --branch "$TAG" "$UPSTREAM" "$tmp/src"
  got=$(git -C "$tmp/src" rev-parse HEAD)
  if [ "$got" != "$COMMIT" ]; then
    echo "error: $TAG is $got, expected $COMMIT" >&2
    rm -rf "$tmp"; exit 1
  fi
  mv "$tmp/src" "$SRC"; rm -rf "$tmp"
fi

# Fresh patched copy: host tools and target tools are built in separate trees
# because both builds write objects with the same names.
patched_tree() {
  rm -rf "$1"
  cp -a "$SRC" "$1"
  for p in "$HERE"/patches/*.patch; do
    git -C "$1" apply "$p"
  done
}

# 2. Host side: afl-cc and the GCC plugins, built against the QNX gcc's
#    plugin headers; the runtime object, built with qcc for the target.
say "Host tools and GCC plugins for $VARIANT"
H=$WORK/host-$VARIANT
patched_tree "$H"
( cd "$H"
  make -s -f GNUmakefile.llvm ./afl-cc
  make -s -j"$JOBS" afl-showmap NO_PYTHON=1   # the plugin makefile checks for it
  make -s -f GNUmakefile.gcc_plugin CC="$NTO_GCC" CXX=g++ \
    ./afl-gcc-pass.so ./afl-gcc-cmplog-pass.so ./afl-gcc-cmptrs-pass.so
  make -s -f GNUmakefile.gcc_plugin CC="qcc -V$QCC_TARGET" CPPFLAGS=-DUSEMMAP=1 \
    ./afl-compiler-rt.o
  # libFuzzer-style harnesses (LLVMFuzzerTestOneInput) link it via -fsanitize=fuzzer
  make -s -C utils/aflpp_driver CC="qcc -V$QCC_TARGET" AR="$NTO_AR" LLVM_CONFIG=false \
    libAFLDriver.a
) > "$WORK/host-$VARIANT.log" 2>&1 || { tail -30 "$WORK/host-$VARIANT.log"; exit 1; }

# 3. Target side: the fuzzer and its tools, cross-compiled with qcc.
say "Target tools for $VARIANT"
T=$WORK/target-$VARIANT
patched_tree "$T"
TOOLS="afl-fuzz afl-showmap afl-tmin afl-analyze afl-gotcpu afl-cmin"
( cd "$T"
  make -j"$JOBS" SYS=QNX ARCH="$ARCH" CC="qcc -V$QCC_TARGET" AFL_NO_X86=1 NO_PYTHON=1 $TOOLS
) > "$WORK/target-$VARIANT.log" 2>&1 || { tail -30 "$WORK/target-$VARIANT.log"; exit 1; }

# 4. Stage.
say "Staging into $OUT"
rm -rf "$OUT"
mkdir -p "$OUT/host/bin" "$OUT/host/lib/afl" "$OUT/target/bin"
cp "$H/afl-cc" "$OUT/host/bin/"
ln -s afl-cc "$OUT/host/bin/afl-gcc-fast"
ln -s afl-cc "$OUT/host/bin/afl-g++-fast"
cp "$H"/afl-gcc-pass.so "$H"/afl-gcc-cmplog-pass.so "$H"/afl-gcc-cmptrs-pass.so \
   "$H/afl-compiler-rt.o" "$H/libAFLDriver.a" "$H/dynamic_list.txt" "$OUT/host/lib/afl/"
mkdir -p "$OUT/host/lib/afl/include"
cp "$H/include/afl-ijon-min.h" "$OUT/host/lib/afl/include/"
for t in $TOOLS; do cp "$T/$t" "$OUT/target/bin/"; done

for lang in c cxx; do
  if [ $lang = c ]; then name=afl-qcc driver=qcc var=AFL_CC wrap=afl-gcc-fast
  else name=afl-q++ driver=q++ var=AFL_CXX wrap=afl-g++-fast; fi
  cat > "$OUT/host/bin/$name" <<EOF
#!/bin/sh
# AFL++ instrumentation with QNX's $driver for $VARIANT (made by build.sh).
# Use it like $driver; -V$QCC_TARGET is added unless you pass your own -V.
here=\$(cd "\$(dirname "\$0")" && pwd)
case " \$* " in *" -V"*) ;; *) set -- -V$QCC_TARGET "\$@" ;; esac
$var=\${$var:-$driver} exec "\$here/$wrap" "\$@"
EOF
  chmod +x "$OUT/host/bin/$name"
done

say "Done"
echo "  compile:  $OUT/host/bin/afl-qcc -O1 -g prog.c -o prog"
echo "  target:   copy $OUT/target/bin/* to the QNX target, then run afl-fuzz there"
