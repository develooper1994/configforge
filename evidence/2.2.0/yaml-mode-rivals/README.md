# YAML mode-for-mode pilot: ConfigForge, LibYAML, and libfyaml

## Scope and controls

- ConfigForge `fa61db90a2570d1f5e19fc2675ccdb3b9fd55313`, **builtin YAML**; [LibYAML 0.2.5](https://github.com/yaml/libyaml/tree/2c891fc7a770e8ba2fec34fc6b545c672beb37e6); [libfyaml v0.9.6](https://github.com/pantoniou/libfyaml/tree/v0.9.6) at `1ed9bae3b1e5fc57e31a14a2ea12810fdf423473`. Linux x86-64 AMD EPYC 9V74, GCC 14.2, static Release -O3 libraries in one benchmark executable. The ConfigForge source is not the LibYAML stack PR.
- Same randomly ordered 24, 2,048 or 16,000 member flat mapping with six seeds per size and style; plain-quoted and escaped-quoted strings, common value semantics. Large documents are about 1.07 MB plain and 1.23 MB escaped. No disk I/O in the timed parse section. No alias, nested tree, multiple documents, scalar typing, source locations or encoder performance ranking.
- **SAX:** complete native event parse and visit every key/value, no result tree. **DOM:** complete parse, retain the mapping and walk it in input order; ConfigForge materializes owned rows for this flat shape, rivals use their native document loaders. Native trees carry additional metadata not counted in the output, so this is a specific end-to-end workload rather than isolated parse throughput. **Select:** complete event parse and retain only one requested result; common filter, not a claim of native rival projection. **Index:** complete event parse, shared owned-array sorting and one indexed lookup; no native indexes or amortized multi-lookup claims.
- Duplicate-key behavior aligned for SAX/DOM: libfyaml `FYPCF_ALLOW_DUPLICATE_KEYS` because the ConfigForge codec and LibYAML preserve repeats. Six extra checks confirm both records stay in order; the index workloads have unique keys. Do not use default libfyaml DOM results with different duplicate policy as like-for-like evidence.
- 432 complete output byte checks against an independent expected transcript, 12 late-invalid rejection checks, 6 duplicate-key checks. Timing only if the outputs match; in timed trials equal count and digest checks remain. 1,152 randomized time samples, including identical ConfigForge A/A on the same CPU; first parse separated from warm steady repeats (one excluded preheat). The first parse uses a fresh process after reading the bytes, not an OS cold-cache test. Process CPU and wall exclude I/O; VmHWM is peak process RSS and includes the already-loaded input. No hardware counter measurements.

## Large warm escaped YAML

Median CPU ms per document, six seeds. Compare across columns **within** each row.

| Mode | ConfigForge | LibYAML | libfyaml |
|---|---:|---:|---:|
| SAX | 6.17 | 11.13 | 14.30 |
| DOM materialize and visit | 7.89 | 13.76 | 17.09 |
| Select one | 5.22 | 10.15 | 12.37 |
| Build index + one lookup | 8.70 | 14.86 | 17.13 |

Same escaped inputs, peak SAX RSS median **3,488 / 2,370 / 2,650 KiB**; ConfigForge used more memory. DOM **5,088 / 8,798 / 16,378 KiB**. On large plain SAX, ConfigForge A/A **5.78 / 5.28 ms** vs libfyaml **5.58 ms**; there is no clear winner between them. These are not cross-platform or whole-format claims. `summary.csv` includes all three sizes, both styles and both phases with CPU, wall and RSS. `runs-aligned.csv` is the unaggregated matrix.

## Reproduce

Put the pinned source trees in `cf`, `yaml`, `fy` beside this code. Build/install LibYAML and libfyaml into `ly` and `fyd` with CMake Release (`-DBUILD_SHARED_LIBS=OFF`; if required by CMake 4 use `-DCMAKE_POLICY_VERSION_MINIMUM=3.5` for LibYAML). Build ConfigForge standalone with `cmake -S cf/lib/serialize -B cb -G Ninja -DCMAKE_BUILD_TYPE=Release -DCF_YAML_BACKEND=builtin`, then `cmake --build cb --target configforge_serialize`. Adjust library directories if the platform uses a different layout.

```sh
inc=$(find cf/lib -type d -name include -printf '-I%p ')
gcc -O3 -Wall -Wextra -Werror -std=c11 $inc -Icb/generated -Ifyd/include -Ily/include \
  rival.c cb/libconfigforge_serialize.a fyd/lib/libfyaml.a ly/lib/libyaml.a \
  -pthread -lm -o rival-aligned
python3 run.py
python3 summarize.py
```
