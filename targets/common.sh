# Shared by targets/*/build.sh. Source it after setting NAME, and REPO and COMMIT for outside code.
#
# Usage of a target script: targets/<name>/build.sh [x86_64|aarch64le]
# It needs ./build.sh to have run for the same variant, and the QNX SDP environment.
# Output: out/qnx-<variant>/targets/<name>/{fuzz_*, fuzz_*.plain, seeds/}
#   fuzz_*        built with AFL_USE_ASAN=1 (finds memory bugs; needs libasan on the target)
#   fuzz_*.plain  built without sanitizers (fast; for long campaigns)
set -euo pipefail

VARIANT=${1:-x86_64}
ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
WORK=${WORK:-$HOME/.cache/aflplusplus-qnx}
AFL=$ROOT/out/qnx-$VARIANT/host/bin
OUT=$ROOT/out/qnx-$VARIANT/targets/$NAME
SRC=$WORK/src/$NAME

[ -x "$AFL/afl-qcc" ] || { echo "error: run ./build.sh $VARIANT first" >&2; exit 2; }
[ -n "${QNX_TARGET:-}" ] || { echo "error: source qnxsdp-env.sh first" >&2; exit 2; }

# The port's source at a fixed commit (targets with code in this repo set no REPO).
if [ -n "${REPO:-}" ]; then
  if [ ! -d "$SRC/.git" ]; then
    git init -q "$SRC"
    git -C "$SRC" remote add origin "$REPO"
  fi
  if [ "$(git -C "$SRC" rev-parse -q --verify HEAD 2>/dev/null)" != "$COMMIT" ]; then
    git -C "$SRC" fetch -q --depth 1 origin "$COMMIT"
    git -C "$SRC" checkout -q --force FETCH_HEAD
  fi
fi

mkdir -p "$OUT/seeds"
HERE=$ROOT/targets/$NAME

# afl_build <c|c++> <output> <harness> <library sources and compiler args...>
# Builds <output> with ASan and <output>.plain without. Each source becomes its own object
# (qcc names objects by basename, so two network.c would clash), compiled in parallel. The
# library objects go into an archive, so only what the harness reaches is linked.
# Paths must not contain spaces.
afl_build() {
  local lang=$1 out=$2 harness=$3; shift 3
  local cc=$AFL/afl-qcc srcs=() flags=() libs=() shim=() a mode dir
  local ar=nto${VARIANT%le}-ar
  [ "$lang" = c++ ] && cc=$AFL/afl-q++
  for a in "$@"; do
    case $a in *.c|*.cc|*.cpp) srcs+=("$a") ;; -l*|-L*|-Wl,*) libs+=("$a") ;; *) flags+=("$a") ;; esac
  done
  # Workarounds only the ASan build needs; see the comments in each file.
  qcc -Vgcc_nto"${VARIANT}" -c -O1 "$ROOT/targets/asan-tsd-shim.c" -o "$OUT/.shim-tsd.o"
  shim=("$OUT/.shim-tsd.o")
  if [ "$lang" = c++ ]; then
    qcc -Vgcc_nto"${VARIANT}" -c -O1 "$ROOT/targets/libcxx-asan-shim.c" -o "$OUT/.shim.o"
    shim+=("$OUT/.shim.o")
  fi
  for mode in asan plain; do
    dir=$OUT/.obj-$mode && rm -rf "$dir" && mkdir -p "$dir"
    export AFL_QUIET=1 CC_LINE="$cc $([ $mode = asan ] && echo -O1 || echo -O2) -g ${flags[*]}"
    [ $mode = asan ] && export AFL_USE_ASAN=1 || unset AFL_USE_ASAN
    printf '%s
' "$harness" "${srcs[@]}" | xargs -P "$(nproc)" -I{} sh -c       '$CC_LINE -c {} -o "'"$dir"'/$(echo "{}" | tr "/." "__").o"'
    local hobj=$dir/$(echo "$harness" | tr "/." "__").o
    find "$dir" -name '*.o' ! -path "$hobj" -print0 | xargs -0 "$ar" rcs "$dir/lib.a"
    if [ $mode = asan ]; then
      $CC_LINE -fsanitize=fuzzer "$hobj" "$dir/lib.a" "${shim[@]}" "${libs[@]}" -o "$OUT/$out"
    else
      $CC_LINE -fsanitize=fuzzer "$hobj" "$dir/lib.a" "${libs[@]}" -o "$OUT/$out.plain"
    fi
  done
  unset AFL_USE_ASAN
  rm -rf "$OUT"/.obj-* "$OUT"/.shim*.o
  echo "built $OUT/$out"
}
