#!/usr/bin/env bash
set -euo pipefail
# Run from the working directory with src/ and the evidence drivers beside it.
arch=$1; abi=$2; endian=$3; runtime=$4; expect=$5; shift 5
b="test-$arch-$abi-$endian-$runtime"
flags=()
if [[ -n "${SYSROOT:-}" ]]; then
  flags+=("-DCMAKE_SYSROOT=$SYSROOT")
fi
if [[ -n "${EMU:-}" ]]; then
  flags+=(-DCMAKE_SYSTEM_NAME=Linux "-DCMAKE_SYSTEM_PROCESSOR=$arch"
          "-DCMAKE_CROSSCOMPILING_EMULATOR=$EMU" -DCMAKE_EXE_LINKER_FLAGS=-static)
fi
"${CMAKE:-cmake}" -S src -B "$b" "-DCMAKE_C_COMPILER=${CC:-cc}" \
  -DCMAKE_BUILD_TYPE=Release -DCF_WITH_CXX=OFF -DCF_TOML_RADIX_TARGET="$abi" \
  -DCF_TOML_RADIX_ENDIAN="$endian" -DCF_TOML_RADIX_RUNTIME="$runtime" "${flags[@]}" "$@"
"${CMAKE:-cmake}" --build "$b" --target configforge_serialize -j "${JOBS:-2}"
includes=("-I$b/generated")
for d in src/lib/*/include; do includes+=("-I$d"); done
link=()
if [[ -n "${SYSROOT:-}" ]]; then link+=("--sysroot=$SYSROOT"); fi
if [[ -n "${EMU:-}" ]]; then link+=(-static); fi
"${CC:-cc}" "${link[@]}" -std=c90 -pedantic -Wall -Wextra -Werror \
  "${includes[@]}" radix-sink.c "$b/libconfigforge_serialize.a" -o "$b/radix-sink"
runner=()
if [[ -n "${EMU:-}" ]]; then runner+=("$EMU"); fi
echo "$b: $(file "$b/radix-sink")"
got=$("${runner[@]}" "$b/radix-sink" --backend)
echo "expected=$expect selected=$got"
test "$got" = "$expect"
# /usr/bin/env permits the same Python process protocol on the native target.
python3 arm-radix-controls.py "${EMU:-/usr/bin/env}" "$b/radix-sink" --word32-boundaries \
  | tee "$b/receipt.json"
