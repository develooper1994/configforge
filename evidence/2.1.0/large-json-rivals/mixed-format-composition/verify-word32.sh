#!/usr/bin/env bash
set -euo pipefail
# Run from the parent of a disposable checkout named src. Before running,
# generate toml-radixword.c and copy it to src/lib/serialize/src/toml.c.
target=$1
emu=$2
mode=$3
compiler=${CC:-"$target-gcc"}
flags=()
if [[ "$mode" == word32 ]]; then
  flags+=(-DCMAKE_C_FLAGS=-DCF_TOML_RADIX_WORD32_EXPERIMENT=1)
fi
if [[ -n "${SYSROOT:-}" ]]; then
  flags+=("-DCMAKE_SYSROOT=$SYSROOT")
fi
b="verify-$target-$mode"
"${CMAKE:-cmake}" -S src -B "$b" -DCMAKE_SYSTEM_NAME=Linux \
  "-DCMAKE_SYSTEM_PROCESSOR=${target%%-*}" "-DCMAKE_C_COMPILER=$compiler" \
  "-DCMAKE_CROSSCOMPILING_EMULATOR=$emu" -DCMAKE_EXE_LINKER_FLAGS=-static \
  -DCMAKE_BUILD_TYPE=Release -DCF_WITH_CXX=OFF "${flags[@]}"
"${CMAKE:-cmake}" --build "$b" --target test_toml configforge_serialize -j "${JOBS:-2}"
"${CTEST:-ctest}" --test-dir "$b" --no-tests=error -R '^unit[.]test_toml$' --output-on-failure
exe="$b/radix-sink"
includes=("-I$b/generated")
for d in src/lib/*/include; do includes+=("-I$d"); done
sysroot_flags=()
if [[ -n "${SYSROOT:-}" ]]; then sysroot_flags+=("--sysroot=$SYSROOT"); fi
"$compiler" "${sysroot_flags[@]}" -std=c90 -pedantic -Wall -Wextra -Werror \
  "${includes[@]}" -static radix-sink.c "$b/libconfigforge_serialize.a" -o "$exe"
file "$exe"
python3 arm-radix-controls.py "$emu" "$exe" --word32-boundaries | tee "$b.json"
