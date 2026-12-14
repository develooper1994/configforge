# TOML radix startup and target selection

This candidate is scoped to binary, octal and hexadecimal TOML integers
and the common converter alignment diagnostic. Existing SIMD selection,
other formats, decimal/float parsing and published release settings are
unchanged. The value is always signed i64; the two-word implementation
uses two 32-bit registers as an algorithm, not a smaller value type.
The 39-digit staging-limit correction is the preceding, separate change.

- `CF_TOML_RADIX_TARGET=portable|auto|word32` selects the reference,
  target-family heuristic or explicit two-word implementation. Default
  `portable` keeps the reference. An explicit two-word implementation
  is valid on a 64-bit target too, but is not assumed faster there.
- `CF_TOML_RADIX_ENDIAN=auto|little|big` describes the expected **target**
  byte order, not the build host's or the file's. No byte swapping of TOML
  text or accumulator storage is needed. A nonmatching or unknown byte
  order falls back to the reference.
- `CF_TOML_RADIX_RUNTIME=OFF|ON` (default OFF) selects compile-time-only
  resolution or a runtime probe. Fixed builds compile only one kernel and
  do not use the runtime cache. `CF_FORCE_PORTABLE` wins over these settings
  for CMake builds.

In runtime builds, the codec and Doctor call `cf_toml_prepare()` before
argument handling. Embedders can call it before creating worker threads.
A library client that skips startup gets the same behavior on first decode.
The process's loaded library publishes one immutable decision atomically;
concurrent initial callers may compute the same pure decision, with no
spin-wait. After publication only one cached read per document is needed.
The parser chooses a kernel per radix literal, never per digit. It does
not execute CPUID for a scalar word-width choice or assume a 32-bit ABI
implies a 32-bit instruction set.

## Evidence

Nine builds on native x86-64 and QEMU ARMv7 little-endian/PowerPC
big-endian exercised early setup, both kernels, matching and intentionally
wrong endianness, and runtime probing on and off. The probed backend
matched the expected one in each. Every build decoded **2,350** valid
spellings exactly and rejected **30** invalid/overflow cases with the
expected diagnostic; [all receipts](receipts.json) have the same typed
output hash. Native startup stress ran in 15 processes with 16 threads
each. C89 amalgamation compiled in both portable and runtime modes.

ARMv7's independent converter error was resolved without disabling any
warning by accessing the flag bytes without an alignment-increasing cast.
The actual ARMv7 CLI passed the corpus and compact conversion; the normal
TOML unit test passed through QEMU. QEMU establishes functionality, not
performance. Repeat on target hardware before turning on an optimized
default. No release claim follows from these scoped tests.

## Reproduce

Put a checkout of the candidate at `src/` in a scratch directory. Copy
`verify-dispatch.sh`, `radix-sink.c` and `startup-concurrent.c` from
here to that directory and copy `arm-radix-controls.py` from the adjacent
[mixed experiment](../mixed-format-composition/WORD32-ENDIAN.md). Example:

```sh
bash verify-dispatch.sh x86_64 portable auto OFF 64
bash verify-dispatch.sh x86_64 word32 little OFF 32  # little-endian x86-64
CC=arm-linux-gnueabihf-gcc EMU="$(command -v qemu-arm)" \
  bash verify-dispatch.sh arm auto auto ON 32
CC=powerpc-linux-gnu-gcc EMU="$(command -v qemu-ppc)" \
  bash verify-dispatch.sh powerpc word32 little ON 64
```
