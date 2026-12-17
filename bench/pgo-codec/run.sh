#!/usr/bin/env bash
# Explicit opt-in, Linux Clang build benchmark. No release or install action.
set -euo pipefail
here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
src=$(git -C "$here" rev-parse --show-toplevel)
test -z "$(git -C "$src" status --porcelain)"
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
export CMAKE_BUILD_PARALLEL_LEVEL=2
clang_path=$(command -v clang)
major=$("$clang_path" -dumpversion | cut -d. -f1)
if command -v "llvm-profdata-$major" >/dev/null; then
  profdata="llvm-profdata-$major"
else
  profdata=llvm-profdata
fi
"$profdata" --version | grep -Eq "LLVM version ${major}[. ]"
git -C "$src" log -1 --format='product %H (%T)' >&2
"$clang_path" --version >&2

compile() {
  local mode=$1
  local log="$work/$mode.log"
  if ! cmake -S "$src" -B "$work/$mode" -G Ninja \
      -DCMAKE_C_COMPILER="$clang_path" -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_EXE_LINKER_FLAGS=-fuse-ld=lld \
      -DCF_LTO=ON -DCF_GC_SECTIONS=ON -DCF_BUILD_TESTING=OFF \
      -DCF_BUILD_EXAMPLES=OFF -DCF_WITH_CXX=OFF -DCF_ENABLE_GATES=OFF \
      -DCMAKE_PROJECT_TOP_LEVEL_INCLUDES="$here/targets.cmake" \
      -DCF_PREVIEW_PROFILE_MODE="$mode" -DCF_PREVIEW_PROFILE="$work/codec.profdata" >"$log" 2>&1; then
    cat "$log" >&2
    return 1
  fi
  grep -F 'CF_LTO: on;' "$log" >&2
  if ! cmake --build "$work/$mode" --target configforge_codec >"$log" 2>&1; then
    cat "$log" >&2
    return 1
  fi
}
compile generate
mkdir "$work/raw"
LLVM_PROFILE_FILE="$work/raw/codec-%p.profraw" python3 "$here/pilot.py" train "$work/data" \
  "$work/generate/tools/bin/configforge-codec" --source "$src"
test "$(find "$work/raw" -type f -name '*.profraw' | wc -l)" -eq 25
"$profdata" merge -o "$work/codec.profdata" "$work/raw/"*.profraw
test -s "$work/codec.profdata"
compile baseline
compile use
for mode in baseline use; do
  strip -o "$work/$mode-codec" "$work/$mode/tools/bin/configforge-codec"
done
python3 "$here/pilot.py" compare "$work/data" "$work/baseline-codec" --candidate "$work/use-codec" --source "$src"
