# LibYAML: per-file GCC option screen

ConfigForge `fa61db90a2570d1f5e19fc2675ccdb3b9fd55313`, libyaml 0.2.5 at `2c891fc7a770e8ba2fec34fc6b545c672beb37e6`; Linux x86-64 AMD EPYC 9V74, Debian GCC 14.2.0. Both production source and ordinary 2048-byte budget untouched. Diagnostic O3 baseline built at 2064 to observe unchanged code; candidate builds kept the ordinary 2048 gate. The only candidate codegen change is appending the flag to **yaml.c**.

| Option | yaml_decode stack frame | GNU size text column (linked binary) |
|---|---:|---:|
| O3 baseline | 2064 | 274584 |
| O2 | 2016 | 273848 |
| Os | 1952 | 271112 |

The standalone object screen also tried `-fconserve-stack` and `--param=large-stack-frame=1024 --param=large-stack-frame-growth=100`: neither reduced the decoder frame. The compiler frame number is not whole-call-stack peak. The GNU size summary is not distribution file size; data grew 128 B in both candidates. No global flag or target-default change.

All three builds passed 3/3 standalone tests. For each: 837 format mode executions (XML intentionally off), 837 exact CBOR projection pairs, 552 TLV pairs. The paired YAML trial added 120 input/mode cases (60 seed/shape documents × select and SAX), with status, stdout and stderr byte-identical for both same-binary controls and the two candidates. The 480 shuffled CPU/RSS observations include an A/A baseline, fresh processes pinned to one logical CPU (not a cold hardware cache), and small, large mapping, alias-heavy, nested alias, and late invalid fixtures. For the large map with select, median process CPU in ms was 3.688/3.574 (A/A), 3.651 (O2), 3.699 (Os); nested alias select was 0.967/0.954, 1.022, 0.997. **No general speed improvement or whole-stack claim.** Keep Os as a size-focused candidate, not a default; repeat on other architectures under end-to-end regressions before any adoption.

## Reproduce

Install the pinned libyaml from its source into a local prefix. Build from the exact pilot source. Configure `cf/bench/format_modes` with Ninja, `-DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=<prefix> -DCF_YAML_BACKEND=libyaml -DCF_WITH_XML=OFF -DCF_FORMAT_CBOR_PROJECTION_PILOT=ON -DCF_FORMAT_MODES_REQUIRE_COVERAGE=ON`. Name the untouched diagnostic build `base`, with `-DCF_STACK_BUDGET=2064 -DCMAKE_EXPORT_COMPILE_COMMANDS=ON`. For the two candidate builds `bO2` and `bOs`, leave the ordinary stack budget and append this local-only snippet to `lib/serialize/CMakeLists.txt`:
```cmake
if(DEFINED CF_DIAGNOSTIC_YAML_FLAG)
  set_property(SOURCE src/yaml.c APPEND PROPERTY COMPILE_OPTIONS "${CF_DIAGNOSTIC_YAML_FLAG}")
endif()
```
Set `-DCF_DIAGNOSTIC_YAML_FLAG=-O2` or `-DCF_DIAGNOSTIC_YAML_FLAG=-Os` respectively. Run `ctest --test-dir <build> -V` for each, then use the included scripts from the parent of the three builds (`python3 flags.py` and `python3 trial.py`). `matrix.csv` is the raw trial output.
