# libyaml stack: inspect what GCC actually allocates

Same ConfigForge source fa61db90a2570d1f5e19fc2675ccdb3b9fd55313 and libyaml 0.2.5 (2c891fc7a770e8ba2fec34fc6b545c672beb37e6) as the [first experiment](../README.md); fresh Linux x86-64 AMD EPYC 9V74, GCC 14.2.0, CMake 4.5.1 Release. Standard 2048-byte per-function limit and parser code remain unchanged in the project.

GCC's `-fdump-rtl-expand` for unmodified `yaml_decode` shows these named stack partitions (not a full accounting of spill slots, return addresses or saved registers):

| Storage | Bytes |
|---|---:|
| decoder state `s` | 664 |
| libyaml `parser` | 480 |
| inlined alias replay `local` | 256 |
| inlined alias replay `tag` | 256 |
| **shared** `ev` and `token` | 104 |
| smaller temporary partition | 56 |

The [explicit event/token union](overlay.diff.txt) still fails at 2064 B. GCC was already overlaying their lifetimes, and the complete YAML object is byte-identical (native `cmp`; sizes 13283 B text and 216 B data). No need to benchmark an identical object.

The [alias-only split](alias-noinline.diff.txt) avoids a new call on ordinary events, unlike the earlier event-wide split. It passes the 2048 B per-function gate (decoder 1536 B, alias replay 752 B), but the active pair on alias paths sums to 2288 B before deeper calls, so the gate passing does **not** prove a lower deepest stack. Linked text grows 464 B. No loss of default coverage: the diagnostic baseline and candidate each passed all three standalone suites (837 mode executions with XML intentionally off, 837 exact CBOR pairs, 552 exact TLV pairs). 72 additional YAML inputs compared exact exit, stdout and stderr.

| Seed | Input | Baseline | A/A | Alias-only |
|---:|---|---:|---:|---:|
| 1321 | short | 0.525 | 0.528 | 0.528 |
| 1321 | maps | 10.772 | 10.791 | 10.548 |
| 1321 | blocks | 5.224 | 5.259 | 5.330 |
| 1321 | aliases | 4.930 | 5.052 | 4.990 |
| 5141 | short | 0.520 | 0.571 | 0.584 |
| 5141 | maps | 11.087 | 11.371 | 11.396 |
| 5141 | blocks | 5.664 | 5.647 | 5.288 |
| 5141 | aliases | 5.142 | 4.916 | 5.183 |

Median CPU milliseconds for select in 216 randomized, core-pinned fresh-process observations, 9 profiles per seed/cohort. No repeatable improvement. **Reject both changes.** Preserve the 2048 B gate; the next useful structural question is whether alias replay can avoid a copy while keeping both the tag and value valid across pool growth and keeping fixed-budget acceptance unchanged. Do not make a cosmetic split merely to pass a metric.

## Reproduce

Follow [the first build](../README.md) using a diagnostic baseline cap of 2064 and unchanged gate for each candidate. Apply exactly one provided patch to a scratch checkout. For the partition report, repeat the native yaml.c compile command from `ninja -t commands`, change output to a temporary object, and append `-fdump-rtl-expand`. Compare YAML objects with `cmp`. Run the [probe](probe.py.txt) after building baseline at `/tmp/yunion-base` and the alias-only variant at `/tmp/yunion-try`; the [raw rows](raw.csv) are measured results, not hosted CI timings.
