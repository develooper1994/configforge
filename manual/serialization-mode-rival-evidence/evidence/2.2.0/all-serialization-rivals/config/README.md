# Matched ConfigForge INI and TOML read modes

ConfigForge fa61db90a2570d1f5e19fc2675ccdb3b9fd55313, standalone static
Release. C rivals: inih 523093ea012a3591550a676f9d811557a1243ee0
(https://github.com/benhoyt/inih), tomlc17
93f6a3eedeaeba594cd6b8831222e1e036823142
(https://github.com/cktan/tomlc17). Linux x86-64 AMD EPYC 9V74, GCC 14.2,
Release -O3. No comparison between different serialization formats.

INI uses 24, 2,048 and 10,000 shuffled unique flat keys with a shared
unquoted-text syntax and six seeds. SAX walks full native decoded callbacks,
DOM materializes the complete mapping into the same owned-row consumer
on both sides, select reads every event before checking the single result,
and index builds the same owned sorted array and performs one lookup.
inih multiline is explicitly off for the common subset. INI is not a
single standardized grammar; no broader dialect compatibility inferred.

TOML tests the same sizes with quoted strings, with and without escapes.
Compare complete native tomlc17 DOM + walk to ConfigForge full materialization
+ walk. Native metadata differs. tomlc17 exposes a tree rather than a native
event parser, so its tree is not ranked against ConfigForge SAX, select
or index. No competing writers are used. No nested/typed TOML claims,
no serializer or encoder ranking, and no claim of arbitrary file coverage.

The runner verifies exact independently generated length-framed
key/value transcripts before collecting measurements. Selected rows
have identical bytes. Late malformed data must fail even when a target
was already found; error wording/positions aren't ranked across engines.
CPU/wall exclude file I/O; process peak RSS includes loaded input. Timed
runs randomize engine order on one logical core. cf2 is the same
ConfigForge executable path as cf, not another implementation. Warm
repetitions exclude one untimed preheat. First parse means fresh process
with bytes loaded, not hardware/OS cold cache.

## Reproduce

Clone the two pinned rivals into `inih` and `tomlc17`. Build
ConfigForge standalone from the pinned commit:
```sh
cmake -S /path/cf/lib/serialize -B /path/cb -G Ninja -DCMAKE_BUILD_TYPE=Release -DCF_YAML_BACKEND=builtin
cmake --build /path/cb --target configforge_serialize
sh build.sh /path/cf /path/cb
python3 run.py
```

`raw.csv` and `summary.csv` record native metrics, `verification.txt`
contains exact output/refusal totals and large warm medians.
