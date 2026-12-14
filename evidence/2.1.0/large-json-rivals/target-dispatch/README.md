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

## Decision hierarchy

Do each check at the earliest point where its inputs are known and remain
valid. Do not hoist a data-dependent safety or semantic check merely to
avoid a branch.

1. **Build time.** A fixed ABI/target, pinned word width, and known target
   byte order should be decided by the build, not the build host. Compile
   out unavailable paths and the runtime probe when a fixed selection is
   sufficient. A forced option never grants instructions the target lacks.
2. **Process startup.** Resolve hardware/OS capabilities and immutable
   policy that were not fixed by the build. For SIMD, this includes OS
   support for the register state where required. Publish once per loaded
   library; late-starting embedders may safely do the same initialization
   on first use. Avoid re-probing as a side effect of each operation.
3. **Document, operation, or batch setup.** Use the cached platform choice,
   then choose the path using facts that vary with the input: format,
   contiguity, buffer length and alignment, or a measured crossover size.
   Resolve them at the widest scope where they stay true. Prefer the
   reference for unknown inputs or a specialization that has not earned its
   place. If a fact changes for a later batch, re-evaluate only that fact.
4. **Kernel and tail.** Enter a specialized loop only inside its safe
   bounds. Keep genuine per-element checks here: digit validity, numeric
   overflow, bounds not proved earlier, and equivalent checks for other
   formats. New work must not change which error wins. Handle an incomplete
   final SIMD word with a bounded tail rather than loading beyond the
   object. Do not add probing, allocation or path selection per element.
5. **Verification and adoption.** Show equal values, ordering and diagnostics
   against the reference, including deliberately mismatched target
   expectations. Then measure actual target hardware, small-input overhead
   and footprint before choosing a faster default. Emulator correctness
   alone is not evidence of a speedup.

In the current TOML candidate, platform detection is at startup, the
parser reads the cached policy once per document, and the 2/8/16 distinction
is made once per literal. The digit loop only validates and accumulates
the number. This also describes the intended hierarchy for future
SIMD/SWAR work; it does not claim a new global SIMD implementation.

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
