# Deferred idea: extensible SWAR/SIMD for x86, Arm and WebAssembly

**Decision (2026-12-14):** record only. Do not implement, open an implementation PR or make it a release gate during the current optimization round. Revisit when the current work has measurements and a disposition. Nothing here changes a default or claims implemented ISA support.

## Coverage candidates, not blanket requirements

| Target | Candidate paths | Where to look for a win |
| --- | --- | --- |
| x86 32-bit | scalar/SWAR32, SSE2, SSSE3/SSE4.x, AVX2 where an OS-enabled 32-bit process supports it; applicable bit operations | byte comparison, shuffle-based classification, mask extraction, integer runs |
| x86-64 | scalar/SWAR64, SSE2/SSSE3/SSE4.x, AVX2, AVX-512 with operation-specific F/BW/VL/VBMI requirements; BMI, POPCNT and other independent scalar helpers where useful | compare narrow versus wide replacement per operation and document size; do not infer POPCNT/BMI or OS state from a vector family name |
| Arm | ARMv7 scalar/SWAR32 and optional NEON; AArch64 scalar/SWAR64, AdvSIMD/NEON, SVE/SVE2 (vector-length agnostic), optional later subextensions; M-profile DSP or MVE on compatible cores only | Linux capability bits and ABI where applicable; scalar on unknown capability, different byte orders and short inputs measured separately |
| Wasm32 / Wasm64 where shipped | portable module and SIMD128 module, optional relaxed-SIMD only if the selected operation has the same exact results on every allowed lowering | select a compatible module in the loader before instantiation; don't hide unsupported instructions behind a branch inside a portable module |

The useful set is determined per operation and target, not every instruction in every extension. Track `detected`, `compiled`, `tested`, and `selected` independently. For platform-specific behavior, see [Linux arm64 ELF hwcaps](https://docs.kernel.org/next/arm64/elf_hwcaps.html), the [WebAssembly SIMD proposal](https://github.com/WebAssembly/spec/blob/main/proposals/simd/SIMD.md), and the [relaxed SIMD semantics](https://github.com/WebAssembly/relaxed-simd/blob/main/proposals/relaxed-simd/Overview.md).

## Extension contract

- Register each kernel by primitive, feature requirements, target, selection policy and fallback. One registry should feed build availability, selection, and tests. Keep baseline objects free of optional instructions, even with LTO. A build must be able to exclude every optional backend and separately compile out runtime probing. Tune crossover thresholds per operation, not one global league table by vector width.
- Decide compile-time constants first (word width, native byte order and baseline ISA). For fat native builds, resolve immutable CPU **and OS** capabilities once at initialization or lazy first use; for fixed-target builds rely only on the stated baseline. Select by size/alignment before entering heavy code, not per byte. Host and wire endian are separate; fixed-width integer output and overflow behavior do not change with the accumulator word size.
- Start with shared bounded primitives: byte search/classification, ASCII/UTF-8, then decimal/radix stages where profiling justifies it. Use the scalar oracle for exact results, first error/offset, tails, capacity and invalid UTF-8. No artificial digit cap, no implicit rounding and no read past the declared span.
- Gate on the same inputs and same outputs: forced scalar/SWAR/vector, unavailable ISA and probe-disabled configurations, little-/big-endian correctness as applicable, randomized and archived corpora, aligned/unaligned boundaries and tiny through large documents. Emulation verifies behavior; native hardware measures performance. Record paired throughput/latency, CPU, peak RAM and executable size. Retain a new path only where the gain survives holdout and target checks.

**Suggested first follow-up:** inventory existing lane kernels and reuse them, then compare one missing backend on one shared primitive end to end. Don't fan out all four architectures before establishing this acceptance method. No change to current JSON/TOML priority.
