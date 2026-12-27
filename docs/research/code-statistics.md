# Code statistics

Measured on 2026-12-27 at commit `46cb4201` (unreleased 2.12.0), on a clean
export of the tree. The counts move with every card; the conclusions are about
the shape.

## Commands

```sh
git archive 46cb4201 | tar -x -C src          # tracked files only
cloc --quiet --csv --by-file --skip-uniqueness src > cloc.csv      # cloc 2.12 (npm "cloc")
cd src
lizard --csv lib tools bindings -x '*/tests/*' > ../lizard.csv     # lizard 1.26.2
lizard -Eduplicate lib tools -x '*/tests/*' -l c                   # its duplicate report
jscpd --min-tokens 100 --min-lines 10 --ignore '**/tests/**,**/*.md' \
      --format c,cpp,c-header,python,rust,go,csharp --reporters console,json \
      --output ../jscpd lib tools bindings                         # jscpd 5.4.4
```

The tables are sums of cloc's per-file rows by language and by top directory
(`lib` is split, and `docs/API.md`, which is generated, stands alone).

## By language

| language | files | code | comment | blank |
| --- | ---: | ---: | ---: | ---: |
| C | 532 | 206656 | 19844 | 23813 |
| Markdown | 466 | 49870 | 107 | 10094 |
| CMake | 289 | 30383 | 4533 | 1778 |
| Python | 143 | 20548 | 3322 | 3428 |
| CSV | 37 | 17860 | 0 | 0 |
| C/C++ Header | 130 | 15695 | 8227 | 2957 |
| JSON | 68 | 7065 | 0 | 2 |
| Rust | 28 | 6774 | 953 | 643 |
| C++ | 50 | 5443 | 506 | 627 |
| Text | 116 | 5061 | 0 | 67 |
| C# | 14 | 3711 | 413 | 436 |
| YAML | 67 | 3646 | 563 | 184 |
| other (27 languages) | 158 | 6495 | 1058 | 513 |
| total | 2098 | 379207 | 39526 | 44542 |

## By directory

| directory | files | code | comment | blank |
| --- | ---: | ---: | ---: | ---: |
| lib/*/tests | 219 | 79359 | 6185 | 9460 |
| lib/serialize | 100 | 40993 | 5146 | 4815 |
| docs | 422 | 37976 | 74 | 6510 |
| tools | 102 | 32870 | 3639 | 3645 |
| lib/config | 69 | 32676 | 7007 | 4150 |
| tests | 382 | 31279 | 3531 | 3012 |
| scripts | 153 | 22194 | 3639 | 2581 |
| lib (other components) | 86 | 19903 | 4040 | 2765 |
| evidence | 116 | 19824 | 153 | 299 |
| bench | 104 | 17938 | 828 | 1086 |
| bindings | 63 | 15469 | 2020 | 1761 |
| docs/API.md (generated) | 1 | 6664 | 0 | 2508 |
| cmake | 70 | 6010 | 1207 | 319 |
| (root) | 25 | 5895 | 151 | 611 |
| examples | 108 | 5761 | 1197 | 764 |
| .github | 23 | 3031 | 426 | 137 |
| actions | 7 | 498 | 133 | 25 |
| packaging | 22 | 349 | 36 | 39 |
| playground | 4 | 244 | 40 | 51 |
| .semgrep | 12 | 190 | 47 | 0 |
| zephyr | 4 | 60 | 16 | 4 |
| oss-fuzz | 3 | 16 | 6 | 0 |
| .clusterfuzzlite | 3 | 8 | 5 | 0 |
| total | 2098 | 379207 | 39526 | 44542 |

`evidence/` holds recorded results; `docs/` counts its CSV history beside the
Markdown.

## Tests against code

| measure | code lines |
| --- | ---: |
| C and C++ under `lib/*/tests` and `tests/` | 89049 |
| C and C++ under `lib/` (not tests) and `tools/` | 124403 |
| ratio | 0.72 |
| every language under `lib/*/tests` and `tests/` | 110638 |
| every language under `lib/` (not tests), `tools/` and `bindings/` | 141911 |
| ratio | 0.78 |

Test data in other formats and the tests in `scripts/` and `bench/` are in
neither line, and `bindings/` mixes its own tests with its code.

## The 15 most complex functions

Cyclomatic complexity, by lizard; `lib`, `tools` and `bindings` without tests:
7026 functions, mean 5.7; 499 above 15, 23 above 50; 44 longer than 100 code
lines. Paths and lines are of the commit above.

| function | where | complexity | code lines | lines |
| --- | --- | ---: | ---: | ---: |
| `defs_apply` | lib/config/src/core/validate.c:2182 | 110 | 239 | 277 |
| `run` | tools/doctor/doctor.c:631 | 110 | 231 | 253 |
| `_field` | bindings/python/src/configforge/_settings.py:263 | 102 | 158 | 163 |
| `def_check` | lib/config/src/core/define.c:400 | 93 | 211 | 217 |
| `cf_builder_create` | lib/config/src/core/config.c:3252 | 90 | 290 | 369 |
| `Contract::Add` | bindings/dotnet/ConfigForge/Settings.cs:772 | 87 | 151 | 152 |
| `cf_text_to_f64_flags` | lib/numeric/src/numeric.c:1405 | 76 | 156 | 185 |
| `yp_peek_node` | lib/serialize/src/yamlparse.c:1388 | 76 | 111 | 120 |
| `toml_string_in` | lib/serialize/src/toml.c:426 | 73 | 193 | 201 |
| `cf_define` | lib/config/src/core/define.c:702 | 68 | 190 | 205 |
| `lex` | tools/query/subset.c:185 | 67 | 104 | 105 |
| `option` | bindings/go/settings.go:426 | 64 | 55 | 55 |
| `toml_number` | lib/serialize/src/toml.c:1663 | 63 | 128 | 144 |
| `doctor_import_systemd` | tools/doctor/systemd.c:92 | 63 | 214 | 227 |
| `ini_document` | lib/serialize/src/ini.c:388 | 61 | 240 | 257 |

## The 15 longest functions

| function | where | complexity | code lines | lines |
| --- | --- | ---: | ---: | ---: |
| `cf_builder_create` | lib/config/src/core/config.c:3252 | 90 | 290 | 369 |
| `ini_document` | lib/serialize/src/ini.c:388 | 61 | 240 | 257 |
| `defs_apply` | lib/config/src/core/validate.c:2182 | 110 | 239 | 277 |
| `run` | tools/doctor/doctor.c:631 | 110 | 231 | 253 |
| `doctor_import_systemd` | tools/doctor/systemd.c:92 | 63 | 214 | 227 |
| `parse` | tools/doctor/engine.c:177 | 49 | 212 | 243 |
| `def_check` | lib/config/src/core/define.c:400 | 93 | 211 | 217 |
| `doctor_import_dotnet` | tools/doctor/dotnet.c:113 | 51 | 209 | 222 |
| `sw_scalar` | lib/config/src/bridge/schema.c:488 | 52 | 205 | 217 |
| `toml_string_in` | lib/serialize/src/toml.c:426 | 73 | 193 | 201 |
| `cf_define` | lib/config/src/core/define.c:702 | 68 | 190 | 205 |
| `doctor_import_git` | tools/doctor/git.c:92 | 37 | 161 | 176 |
| `expand_entry` | lib/config/src/core/validate.c:1204 | 59 | 160 | 180 |
| `_field` | bindings/python/src/configforge/_settings.py:263 | 102 | 158 | 163 |
| `cf_image_write_with` | lib/config/src/bridge/image.c:227 | 39 | 158 | 176 |

## Files over 3000 lines

| file | lines |
| --- | ---: |
| `docs/API.md` (generated) | 9172 |
| `docs/Codemap.md` (generated) | 6991 |
| `lib/config/src/core/config.c` | 4963 |
| `tools/gen/contract.c` | 4828 |
| `lib/cxx/include/configforge/configforge.hpp` | 4525 |
| `docs/Guide.md` | 4329 |
| `bench/bench.c` | 4315 |
| `lib/serialize/src/toml.c` | 3280 |
| `tools/doctor/engine.c` | 3225 |
| `docs/Design.md` | 3175 |
| `CHANGELOG.md` | 3063 |

## Duplicated code

jscpd: 39 exact clones, 665 lines of 172230 (0.39%) in 354 files. lizard's
duplicate extension, which also matches renamed copies, reports 1.18%. The
largest groups:

| lines | where |
| ---: | --- |
| 18 to 43, eight clones | `tools/configforge/run_win32.c` and `tools/gen/spawn_win32.c` |
| 13 to 30, several | `lib/platform/src/{none,posix,win32}` |
| 21 | `lib/serialize/src/avro.c:804` and `ion.c:202` |
| 20 | `tools/doctor/dotnet.c:315` and `systemd.c:299` |

## What is worth splitting or sharing

Each judged by reading the place, not by the number.

1. **Share the Windows process start (worth doing).** `run_win32.c` and
   `spawn_win32.c` each have `to_wide`, `own_dir`, `join`, `is_file`,
   `try_dir`, the same `PATH` walk (down to the quotes around an entry) and
   `put_arg`, the quoting that `CommandLineToArgvW` reads back. Quoting an
   argument is security-sensitive, and a fix made in one of two copies is how it
   breaks. These go into one file under `tools/`.
2. **Split `tools/gen/contract.c` by its own sections (worth doing).** Banner
   comments already separate `check`, the C writer, the C++ header writer (from
   line 876), Rust (2403), Python (2969), the contract as JSON (3443) and
   `schema --from` (4128). A file each, no logic moved.
3. **Split `lib/config/src/core/config.c` (worth doing, after 2).** The
   builder's setters (to about line 2700), creation (`cf_builder_create`),
   derivation, write-back (`cfi_write`, about 4150 to 4450) and the getters are
   separate concerns that share the structures. Each new file goes into the
   amalgamation list (`docs/Architecture.md`).
4. **Move the "skip n bytes" loop to `binscan.c` (small).** `av_past` and
   `ion_skip` are the same lines apart from the struct's name, and `th_past` in
   `thrift.c` has the same signature. It is on a reading path: count before and
   after.
5. **A function a subcommand in `doctor`'s `run` (when it next grows).** Its
   complexity of 110 is a chain of `strcmp` with each command's argument checks
   inline. The engine would not change.
6. **Leave `defs_apply` and `cf_builder_create` whole for now.** They are the
   resolution pipeline: ordered phases over shared locals, commented where the
   order matters. Cutting them moves the order into call sites. Cut one only in
   a card that changes a phase.
7. **Leave the parsers, the platform files and the C++ header.** `ini_document`,
   `toml_string_in` and `yp_peek_node` are state machines; the `none` platform
   repeats POSIX on purpose, so that a target without an operating system links;
   `configforge.hpp` is one header by decision (D-47).
