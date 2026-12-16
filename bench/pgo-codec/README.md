# Opt-in codec PGO study (Linux Clang)

This is a benchmark, not a build or release change. Use a clean checkout with Clang, same-major llvm-profdata, LLD, CMake, Ninja, binutils strip and Python 3. Run:

```sh
bash bench/pgo-codec/run.sh > /tmp/configforge-codec-pgo.json
```

The experiment builds only the codec and its private serialization dependency with GC+LTO, instrumented GC+LTO, and strictly matched PGO+GC+LTO. Training runs familiar TOML/YAML/INI fixtures plus a generated workload; the validation corpus has different inputs and byte hashes. It verifies byte-identical stdout/stderr and exit success and reports 21 interleaved invocations per case. Nothing is installed or uploaded. This does not cover Doctor, gen, other operating systems, public SDK, embedded stack use, full package reproducibility, or release eligibility.

## Hosted evidence

Exact product `f74779ccee4aada01e7b74e91ede6dcbad031cb5`, Clang/LLVM 21.1.8, Ubuntu x86-64. [Archive + synthetic preview](https://github.com/develooper1994/configforge/actions/runs/49281748735/job/151626085159), receipt artifact 16748274010; [initial synthetic-only profile preview](https://github.com/develooper1994/configforge/actions/runs/49281481219/job/151625145001). Both passed strict profile compilation. With archive + synthetic training, stripped codec `238016` → `234584` bytes (1.44% smaller).

| Corpus | Operation | Median wall ms, LTO → PGO | Median CPU ms, LTO → PGO |
| --- | --- | ---: | ---: |
| generated | check→check | 3.332 → 3.338 | 2.754 → 2.246 |
| generated | convert→json | 7.425 → 7.426 | 4.235 → 3.826 |
| generated | convert→toml | 7.403 → 3.354 | 3.4 → 3.067 |
| archive | check→check | 1.271 → 1.263 | 0.56 → 0.575 |
| archive | convert→json | 1.266 → 1.262 | 0.559 → 0.541 |

No clear archive speedup; tiny tests are sensitive to runner variance and startup, especially the generated JSON→TOML wall time. Treat smaller synthetic CPU times as a lead for further validation, not a general runtime claim. PGO stays out of stable release flags. The earlier GCC missing-profile check remains unresolved for GCC; this is a verified Clang workflow, not a GCC diagnostic waiver.
