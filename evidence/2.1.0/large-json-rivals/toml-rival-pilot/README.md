# TOML 1.1 rival scope probe

The first shared typed pilot reads a top-level scalar table into the same
sorted, length-prefixed typed serialization. It covers booleans, UTF-8
text with an escape, signed minimum, positive hex maximum, and binary.
No timing or ranking before the accepted work matches.

| Parser or suite | Checked release | Exact commit |
| --- | --- | --- |
| [toml++](https://github.com/marzer/tomlplusplus/releases/tag/v3.5.1) | 3.5.1 | efd80e03356af65c7d4e61c56ffb326b34f8d0f4 |
| [toml11](https://github.com/ToruNiina/toml11/releases/tag/v4.4.0) | 4.4.0, explicit `spec::v(1,1,0)` | be08ba2be2a964edcdb3d3e3ea8d100abc26f286 |
| [toml-test](https://github.com/toml-lang/toml-test/releases/tag/v2.2.0) | 2.2.0, fetched; not run yet | ce08da1ddb075d1c7596d663c7fcba9a2ae02c5c |

The baseline ConfigForge TOML source matches dev at f74779c (library used
for the JSON candidate; its TOML source is untouched). All three emitted
identical values on the 36-bit input. The old ConfigForge path alone
refused a fitting 40-bit binary token, confirming a real mismatch, not a
timing result. Do not time that rejection as less CPU. Bring in the exact
[#261](https://github.com/develooper1994/configforge/pull/261) head
for the next lane and compare unchanged fixtures before benchmarking.
The adapter does not implement tables, arrays, floats, dates or repeated
key bookkeeping. Do not use its pilot output to claim complete conformance.

Build `pilot.cpp` three times, with C++17 and `-O3 -DNDEBUG`: define
`LAB_TOMLPP` and add the pinned toml++ include directory for `tomlpp`;
define `LAB_TOML11` and add the pinned toml11 include directory for
`toru`; use ConfigForge's configured include/defines and link the built
`libconfigforge_serialize.a` and `-lm` for `cf`. Run
`python3 pilot.py` beside those three executables. The exact reproduction
uses GCC 14.2.0 and seed 868088.
