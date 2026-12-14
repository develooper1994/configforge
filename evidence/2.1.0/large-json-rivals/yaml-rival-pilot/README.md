# YAML: first same-input measurements

**Short version:** rapidyaml was fastest on the two generated flat-map
shapes without dense escapes. On escape-heavy strings, it and ConfigForge
builtin were essentially tied in this pilot. **Different YAML features
change the comparison:** only 25 of 50 eligible flat-text vendor fixtures
matched the oracle on all four adapters. No general YAML winner is claimed.

## Identical work

All comparators read the same UTF-8 buffer and export a sorted map of
key/text bytes. Check output against the generator/fixture oracle before
measuring. ConfigForge wraps its builtin, LibYAML and libfyaml event paths.
rapidyaml parses into its owned arena (not in-situ), then exports the same
rows. The generated workloads are flat text mappings; they do not exercise
alias replay, typed schema inference, tags, complex keys or multiple YAML
documents. Do not use these times to rank such work.

| Case | ConfigForge builtin | ConfigForge + LibYAML | ConfigForge + libfyaml | rapidyaml |
| --- | ---: | ---: | ---: | ---: |
| 21 keys | 8.0–8.5 µs | 18.5–19.8 µs | 16.9–18.5 µs | 4.8–5.3 µs |
| 4,200 keys (~290 KiB), plain quoted text | 2.76–2.83 ms | 5.59–5.78 ms | 4.77–5.17 ms | 2.00–2.09 ms |
| 550 escape-heavy values (~237 KiB) | 2.08–2.14 ms | 2.91–2.95 ms | 5.80–5.95 ms | 2.08–2.09 ms |

Ranges are the two dataset medians, not confidence intervals. Warmed
process CPU time, sorted output construction included; input reads and
printing excluded. 11 shuffled paired rounds per case, AMD EPYC 9V74,
CPU 4, GCC/G++ 14.2 Release. No wall-time, allocation, or peak-RSS
conclusion from this pilot.

## Honest differences and build limits

The [yaml-test-suite](https://github.com/yaml/yaml-test-suite) data branch
at `6ad3d2c62885d82fc349026c136ef560838fdf3d` had 231 direct JSON
oracles. The adapter selected 50 single flat mapping oracles with text
values. Matches: **44 builtin, 37 LibYAML, 44 libfyaml, 32 rapidyaml**;
all four matched 25. The remaining cases include adapter shape/stream
limits, unsupported tag policies, and actual parse/output differences.
These counts are for the **pilot adapters**, not a conformance ranking
of the libraries. Nonmatching cases were not timed or deleted:
[status, digests and diagnostics](fixtures.jsonl).

The default 2048-byte stack check rejected ConfigForge + LibYAML 0.2.7:
`yaml_decode` used 2064 bytes in this build. Builtin's decoder frame was
768, libfyaml's 1600. For this **hosted experiment only**, all ConfigForge
builds explicitly use `CF_STACK_BUDGET=4096`; no source or release gate
changed. libfyaml 0.9.6 requires the POSIX declaration of posix_memalign in
its header; all three C builds use the same `-D_POSIX_C_SOURCE=200809L`.
This is not an embedded target acceptance test.

## Reproduce

- ConfigForge dev `f74779ccee4a4ada01e7b74e91ede6dcbad031cb5`.
- [LibYAML 0.2.7](https://github.com/yaml/libyaml/releases/tag/0.2.7)
  `1ed9bae3b1e5fc57e31a14a2ea12810fdf423473`.
- [libfyaml 0.9.6](https://github.com/pantoniou/libfyaml/releases/tag/v0.9.6)
  `1ebd83d894d4fc476a23977e85a2164c28aadf6b`. Stable track; the newer 1.0.0-rc2 is not mixed in.
- [rapidyaml 0.16.0](https://github.com/biojppm/rapidyaml/releases/tag/v0.16.0)
  `f8ac8dd50f4f7916579d55a05ebf9c6488e52670`; use asset `rapidyaml.v0.16.0.singlehdr.hpp`
  renamed `rapidyaml.hpp`, SHA256
  `0d0b8076174cf62f034406b03529fda542ebc9a17506d3bd6d949aedc4bfa6ab`.

Build the two dependencies with CMake Release, shared enabled, installing
to `ly-install` and `fy-install` under the work directory. For ConfigForge
build `configforge_serialize` in `cfb` (builtin), `cfly` (libyaml with
prefix ly-install), and `cffy` (libfyaml with prefix fy-install) with
`CMAKE_EXPORT_COMPILE_COMMANDS=ON`, the flags above, and
`-DCF_YAML_BACKEND=<name>`. All paths below are local to the work directory.

```sh
python3 build.py .
ulimit -c 0
python3 fixtures.py suite bin builtin libyaml libfyaml rapidyaml
taskset -c 4 python3 run.py bin 741100 builtin libyaml libfyaml rapidyaml
taskset -c 4 python3 run.py bin 709851 builtin libyaml libfyaml rapidyaml
```

[Raw panel A](a.jsonl) · [raw panel B](b.jsonl). Each row preserves the
seed, input and output digest, CPU median and all raw samples. Only original
scripts and measurements are committed; no external parser sources or
vendor input data redistributed.
