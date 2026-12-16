# P-7: decimal limb scaling on current dev

A focused refresh of #238 on base `52911a2de8982bedf43099d9e84cf7750bf4c9b1`. The exact conversion multiplies by up to 10^9 per pass without changing rounding or accepted syntax. The old global instruction-count baseline was not imported.

Linux x86-64, AMD EPYC 9V74, GCC 14.2.0 Release, ordinary (non-PGO) codec build with the same options in both trees. The probe generates JSON and TOML documents with 16,500 numbers per document. Three independent deterministic seeds, eleven randomized-order paired runs per cell, one untimed warm-up per binary. `check` is timed; separate exact `convert --to json --strict --compact` output and stderr comparisons all matched. Binary sizes are unstripped, 279,880 vs 279,920 bytes. Numeric unit suites in C/de_DE/tr_TR passed in both builds.

- Hard exponent/mantissa cohort: **40.1–45.2% less median CPU** and **40.0–45.0% lower median wall time**, depending on seed and format (see raw data).
- Ordinary decimal cohort: **5.0% less to 6.2% more median CPU**. Roughly two milliseconds per subprocess; this mixed result does not establish a gain or a repeatable regression.
- The wait4 RSS counters can inherit the parent process high-water mark across spawn; equal values here do not establish an application memory result. No cross-architecture speed claim.

Reproduce: configure the unchanged and patched worktrees as `base` and `pilot`, with Ninja, `CMAKE_BUILD_TYPE=Release`, `CF_BUILD_TESTING=ON`, and `CF_BUILD_EXAMPLES=OFF`, `CF_WITH_CXX=OFF`, `CF_ENABLE_GATES=OFF`. Build `configforge_codec` and `test_numeric` into neighboring `base-build` and `pilot-build` directories, then run `python3 measure.py <parent-work-directory>`. Raw paired samples and input/output hashes are in [metrics.json](metrics.json).
