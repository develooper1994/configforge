# AArch64 correctness: TOML radix integers without a staging cap

The mixed JSON/TOML survivor, its reported wins, and the rejected
JSON early-exit composition are preserved in [the mixed report](README.md).
This follow-up isolates **only** the TOML radix reader from that candidate.
Nothing here changes dev, main, the JSON path, or a release default.

Binary, octal, and hexadecimal integers are validated and accumulated
in one forward pass without copying their digits to a scratch buffer.
The loop keeps constant extra state as the token grows. It still respects
the enclosing document's limits. For TOML 2/8/16 the positive result must
fit signed i64, up to 2^63-1. Leading zeros do not count against the value
range. A syntactically invalid suffix must still be diagnosed as malformed
even if the earlier prefix overflowed. No rounding, BigInt, or float
fallback is introduced. Base 10 and real numbers are outside this change.
[TOML 1.1.0 integer grammar](https://toml.io/en/v1.1.0#integer).

## Verified in QEMU

Debian QEMU user-mode 10.0.13; GCC cross 14.2.0, binutils 2.44.
Both builds were static AArch64 Linux Release executables, C++ disabled:
real-enabled/flexible limits, and real-disabled/fixed limits. The regular
TOML test passed in each. In each build, **1,198** valid spellings
produced exact JSON integers, and **30** malformed or out-of-range
inputs were rejected with the expected diagnostic class. This included
six successful inputs with 65,536 leading zeros per build, and a
malformed suffix after a 65,536-digit overflowing run per radix. The
two runs had identical [typed output receipts](arm-radix-receipt.json).
These are correctness checks, not real-hardware latency or CPU results.

## Reproduce

Use a clean, disposable checkout of `1efc86aa4bcca8011627a9f75eee86a7c05ca1e2`. Have an AArch64
Linux cross-C compiler, CMake, Python 3, and `qemu-aarch64` available.
Below, run from the parent of that checkout, named `src`. If the
cross-compiler requires an explicit sysroot, add `-DCMAKE_SYSROOT=...`.
The unmodified and generated TOML source Git blob IDs are respectively
`9c8eacb8e231040d7e0acb259b25e5116851c9f7` and
`eb6b7cd0e8f38ef8ab51a88204b4639a6fbaffbf`.

```sh
E=src/evidence/2.1.0/large-json-rivals
# Copy arm-radix-controls.py from this follow-up alongside the disposable checkout.
python3 "$E/first-warm-radix/toml-radix.py"
sed -n '/^from pathlib import Path/p;/^t=Path/,$p' \
  "$E/mixed-format-composition/combine-sources.py" | python3 -
cp toml-radixwide.c src/lib/serialize/src/toml.c

for profile in default fixed; do
  build="arm-$profile"
  set --
  if [ "$profile" = fixed ]; then
    set -- -DCF_FIXED_LIMITS=ON -DCF_WITH_REAL=OFF
  fi
  cmake -S src -B "$build" -DCMAKE_SYSTEM_NAME=Linux \
    -DCMAKE_SYSTEM_PROCESSOR=aarch64 -DCMAKE_C_COMPILER=aarch64-linux-gnu-gcc \
    -DCMAKE_EXE_LINKER_FLAGS=-static -DCMAKE_BUILD_TYPE=Release \
    -DCF_WITH_CXX=OFF -DCMAKE_CROSSCOMPILING_EMULATOR="$(command -v qemu-aarch64)" "$@"
  cmake --build "$build" --target test_toml configforge_codec
  ctest --test-dir "$build" --no-tests=error -R '^unit[.]test_toml$' --output-on-failure
  python3 arm-radix-controls.py "$(command -v qemu-aarch64)" "$build/tools/bin/configforge-codec"
done
```
