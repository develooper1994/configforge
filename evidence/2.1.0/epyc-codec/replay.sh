#!/usr/bin/env bash
set -euo pipefail
export LC_ALL=C
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)
source_repo=$(cd "${1:?pass a ConfigForge checkout with the pinned commit}" && pwd -P)
commit=f74779ccee4a4ada01e7b74e91ede6dcbad031cb5
tree=3b3151ed7df2b0fd3586b40c976d34516e95158c
cmake_bin=${CMAKE:-cmake}
jobs=${JOBS:-4}
root=$(mktemp -d "${TMPDIR:-/tmp}/configforge-epyc.XXXXXXXX")
printf 'Experiment workspace: %s\n' "$root"
test "$(git -C "$source_repo" rev-parse "$commit^{tree}")" = "$tree"
mkdir "$root/src"
git -C "$source_repo" archive "$commit" | tar -x -C "$root/src"
cd "$root"
patch -d src -p1 < "$here/driver.patch"
cp src/lib/serialize/src/json.c json.orig.c
cp "$here/"*.py .
"$cmake_bin" -S src -B native -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_COMPILER=gcc -DCMAKE_C_FLAGS_RELEASE="-O3 -march=native -g -DNDEBUG" \
  -DCMAKE_EXE_LINKER_FLAGS=-pg -DBUILD_TESTING=OFF
build() {
  "$cmake_bin" --build native --target configforge_codec -j "$jobs"
  cp native/tools/bin/configforge-codec "native-$1"
  strip -o "native-$1.stripped" "native-$1"
}
build scalar
for width in 32 64; do
  python3 make_span.py "$width"
  build "$width"
done
python3 native_bench.py | tee native-receipt.txt
for width in 32 64; do
  python3 make_prefix.py "$width"
  build "p$width"
done
python3 prefix_bench.py | tee prefix-receipt.txt
python3 make_prefix.py 32
patch -d src -p1 < "$here/swar.patch"
build combo
python3 combo_bench.py | tee combo-receipt.txt
python3 functional.py | tee functional-receipt.txt
wc -c native-*.stripped
size native-scalar native-32 native-64 native-p32 native-p64 native-combo
