# A 32-bit TOML accumulator across byte orders

This opt-in candidate builds on the [uncapped TOML radix reader](ARM-RADIX.md).
It affects only base 2, 8, and 16. On the experimental path, keep high
and low unsigned 32-bit words, shift both, and pass the top bits of the
low word into the high word. A shift can overflow only if a bit discarded
from the high word was set. The overflow flag stays true, but input
validation continues so malformed syntax still takes priority. The
64-bit value is built once, after the loop. The signed i64 range is
unchanged. No bytes of the accumulator are reinterpreted or byte-swapped:
the names "high" and "low" denote significance, not memory addresses.

The default within this lab patch remains the scalar uint64_t-style
accumulator. Select the 32-bit implementation when compiling via
`-DCF_TOML_RADIX_WORD32_EXPERIMENT=1`; no runtime dispatch is involved.
Do not infer speed from correctness or emulate the hardware benchmark.
The compiler can already lower a 64-bit shift to word operations on
a 32-bit target. In the TOML translation unit, GNU size reported ARM
20,550 → 20,538 bytes in its text column and PowerPC 35,106 → 35,170.
Neither is a whole-program footprint result or a reason to change defaults.

## Verification

GCC 14.2.0 and QEMU user-mode 10.0.13. Both binaries were 32-bit Linux:
ARM EABI little-endian and PowerPC big-endian, as verified by ELF headers.
For each, the scalar reference and word32 candidate run the regular
TOML test and the same public-decoder typed receipt tests. Carry cases
target 31/32/33 bits and a mixture of high/low patterns; long-prefix,
overflow and malformed-tail checks remain in the corpus. All four runs
passed the TOML unit test, had 2,350 exact integers and 30 rejected
inputs, and matched the same [typed output hash](word32-endian-receipts.json).

The full converter also passed the expanded corpus on PowerPC for both
implementations. On ARMv7, the existing converter source at
`tools/codec/convert_core.c:738` triggered GCC `-Werror=cast-align`
in **both** builds. This is an independent build diagnostic, not an
established runtime defect. No warning was suppressed. The four-way
comparison instead uses the same public TOML decoder harness for every
arm; don't equate it to an ARMv7 CLI build.

## Reproduce

Using a disposable checkout as in [ARM-RADIX.md](ARM-RADIX.md), stop
once `toml-radixwide.c` has been generated. Copy the control script,
generator, harness and build wrapper beside that file. Then:

```sh
python3 radix-word32.py
cp toml-radixword.c src/lib/serialize/src/toml.c
for mode in scalar64 word32; do
  bash verify-word32.sh arm-linux-gnueabihf "$(command -v qemu-arm)" "$mode"
  bash verify-word32.sh powerpc-linux-gnu "$(command -v qemu-ppc)" "$mode"
done
```

The generated TOML blob is `789096f17cc180e7fd7774954313c04e9a77e8a4`.
Override `CC`, `CMAKE`, `CTEST` and `SYSROOT` when needed. With
separately unpacked toolchains put their binaries on PATH and point
the compiler at the matching target headers/libraries. The experiment
does not change dev/main, the public value type, or release defaults.
