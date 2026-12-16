# Struct inventory and TOML plan-item experiment

Baseline ConfigForge dev `ee13d7401ac5a294f229d7aca3fd62add13aeaca`.
Native Linux x86-64 (AMD EPYC 9V74 VM), GCC 14.2, CMake Release, default
profiles. No production source changes in this evidence commit.

## Inventory

`inventory.tsv` indexes 348 source-level struct definitions detected in
375 tracked C/C++ source/header files: 35 serialization implementation,
119 other implementation, 88 header/binding ABI-review and 106
test/benchmark/example. These categories are an initial routing pass,
not a guarantee of ABI status. `inventory.py` is a lexical scan: it is
not a preprocessor or ABI checker and can miss macro-generated declarations
or overcount mutually exclusive branches.
`padding-x86-64.txt` is the distinct GCC/G++ `-Wpadded` diagnostic set:
230 diagnostics at 190 source lines, not 230 structs. Missing warnings
do not imply optimal cache layout. Inactive OS/profile branches, notably
default-off XML, still need their own compiler passes.

All 35 serialization-source records were triaged by family:

| Family / types | Decision |
| --- | --- |
| TOML: `toml_item`, `toml_open`, `toml_scan` | Tagged item and narrow enum storage separately below; scanner tail measured in prior checkpoint. |
| TOML: `toml_node`, `toml_section`, `toml_dkey`, `toml_enc` | Node is densely laid out at 28 B; a plain reorder cannot shrink it. Section needs start and line-tracker state. Dotted key and encoder retain bounded scratch; do not narrow offsets or lift scratch to heap without profile evidence. |
| JSON: `js_scan`, `js_enc` | Scanner A/B measured previously; encoder's fixed workspace/lifetime first. |
| YAML: `yaml_ev`, `yaml_scan`, `yaml_level`, `yaml_rec`, `yaml_anchor`, `yaml_enc` | Event reordered below; scanner tail measured earlier. Level already holds two bytes. Retained anchor/record tables are candidates for bounded SoA without reducing coordinate/range limits. Preserve encoder workspace contract. |
| Built-in YAML: `yp_tagdef`, `yp`, `yp_props` | Tag def arrays describe grammar; parser/options carry borrowed text. Profile lexer and retained event counts before splitting. |
| CBOR: `cbor_head`, `cbor_scan`, `cbor_enc` | Head narrowed only for values bounded by wire grammar; scanner and encoder keep explicit byte loads and offsets. |
| INI: `ini_names`, `ini_name`, `ini_scan`, `ini_run`, `ini_enc` | Index context reorder did not shrink it. Entries have adjacent narrow metadata and full-size positions/epochs; do not narrow silently. Small cursor and run state are not priority; retain bounded encoder scratch. |
| XML: `xml_name`, `xml_slot`, `xml_level`, `xml_scan` | Optional Expat build not yet measured in this round. Tables are repeated, but index/owner/depth are active; test on XML-enabled build before changing widths. |
| Properties `prop_scan`, TLV `tlv_scan` | Cursor and diagnostic buffers are per decode, not bulk arrays. Keep TLV wire endian normalization separate; profile hot cursor operations before rearranging. |
| Codec `cf_format_info`, `compose_frame`, detection `trial` | Static registry or bounded per-call state; inspect detect-heavy workload before investing. No ABI changes. |

## TOML: actual workspace saving

The plan-item array uses two 32-bit fields plus a separate tag byte,
with tail padding on this target. Store the tag in the high bit of the
existing unsigned ID instead. `toml_room` already caps node capacity at
`UINT32_MAX / 4`; `toml_plan_room` already caps section capacity at
`UINT32_MAX / 2`. IDs are assigned strictly below those capacities. The
tag is cleared before indexing a node, and a section's ID is unchanged.
This does not add a new input cap, use bitfields, depend on byte order, or
touch externally visible structs, files or callbacks.

| Fixture | Baseline work bytes | Tagged work bytes | Saved |
| --- | ---: | ---: | ---: |
| One array of tables | 3,976 | 3,720 | 256 B (6.4%) |
| 6,000 flat keys, no table planning | 718,080 | 718,080 | 0 |
| 10,000 groups, many sections | 7,416,068 | 7,154,180 | 261,888 B (3.5%) |
| Interleaved nested arrays (5,000 groups) | 6,478,564 | 6,216,676 | 261,888 B (4.0%) |

The actual item stride was **12 to 8 B**. Workspace counts are bytes
requested from the sink and retained for one decode, including earlier
growth blocks; they exclude allocator metadata/alignment and are not
process RSS. Work request counts were unchanged. The linked codec
`.text` section fell 64 B (180,822 to 180,758); the stripped file was
259,504 B for both. The 12-seed pilot and independent 12-seed holdout
gave large-case CPU medians of −5.0% / −2.6% for interleaved and
0.0% / −2.3% for many sections, with wide pair variation. Do not credit
a stable speedup or a cache-miss reduction. All 96 valid CLI results and
72 ordinary rejection diagnostics matched byte for byte, including
locations. The tagged build also passed 17 focused codec tests.

## Other independent layout changes

Exact native sizeof obtained from compiler-emitted symbol lengths:

| Struct | Before | After | Basis |
| --- | ---: | ---: | --- |
| TOML open path entry | 8 B | 6 B | Three enum states fit in existing byte type; a 32-entry array saves 64 B before enclosing-layout effects. |
| YAML transient event | 56 B | 48 B | Group pointer/size fields; no narrowed locations/pointers. |
| CBOR item head | 32 B | 24 B | Major type 0–7, info 0–31 and two canonical booleans; retain lengths/offsets and explicit wire reads. |
| INI name-index context | 64 B | 64 B | No memory benefit; not a candidate for porting. |

A separate combined build restored baseline TOML item layout, applied
the four small variants and ran 19 matching CTest checks successfully.
No end-to-end speed, peak-memory or multilib claims are made for them.

## Reproduce and continue

Use sibling `base` and `tagged` checkouts of the baseline. Apply
`toml-item.patch` only to `tagged`. Configure CMake Release and build
the repository, then compile the same runner against each executable tree:

```sh
cmake -S "$D" -B "$D/build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCF_BUILD_TESTING=ON
cmake --build "$D/build"
cc -O3 -std=c89 -pedantic-errors -I"$D/build/staged/include" "$E/probe.c" "$D/build/libconfigforge_serialize.a" -lm -o "$D/probe"
cp "$D/build/tools/bin/configforge-codec" "$D/codec"
python3 "$E/measure.py" /path/to/parent 15981 > toml-raw.csv
python3 "$E/measure.py" /path/to/parent 74231 > toml-holdout.csv
```

Here `D` is each checkout in turn and `E` is this evidence directory.
Run measurement after preparing both builds. Fix a CPU where possible
and otherwise control competing work, temperature and frequency.
Reproduce native symbol sizes with `python3 "$E/layout_probe.py" /path/to/parent`.
Repeat the compiler inventory in a clean build with flags
`-Wpadded -Wno-error=padded` for both C and C++. Prioritize high-cardinality
YAML/INI/XML records, then the opaque core/keyspace and arena internals in
the index; note no-win cases rather than trying forced packing indiscriminately.
Before production: exact native ARM64, 32-bit and true BE correctness,
local workspace/RSS and native speed, applicable gates, and separate trials.
No hardware performance-counter claim is made here.
