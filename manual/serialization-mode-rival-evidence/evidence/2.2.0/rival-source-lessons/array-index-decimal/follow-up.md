# Follow-up: table-free 32-bit array index

Same exact ConfigForge dev and fixture as [the initial pilot](README.md).
The additional candidate narrows the repeated decimal divisions to the
actual cf_u32 index width and renders backwards into ten scratch bytes.
It needs no lookup table. Apply narrow.patch *instead of* pairs.patch.

Two rounds of 15 randomly interleaved quadruples per size, on one pinned
native x86-64 CPU, GCC 14.2 C89 Release. The base and A/A binaries are
byte-identical. The same test harness checks all generated keys, values
and the array count in each process. Port, serialization and layering
passed for the table-free candidate.

| Candidate | 10,000 items, round 1 | round 2 | Linked text delta |
|---|---:|---:|---:|
| A/A | -1.35% | -1.27% | 0 B |
| Digit pairs | -7.86% | -8.10% | +608 B |
| Table-free 32-bit | -4.22% | -7.52% | +320 B |

Percentages are medians of paired CPU differences relative to the base.
At 8 items there was no clear effect relative to A/A noise. This measures
in-memory CBOR decoding and key building only, not file I/O or resolution.
The smaller candidate is the first portability follow-up, not a merge
recommendation. Retain both alternatives pending 32-bit, big-endian and
other-compiler checks.

Use the original build instructions to produce base, aa and pairs. Restore
flatten.c to the base, apply narrow.patch and rebuild to produce narrow.
Run run-follow-up.py in the directory containing the four executables,
preferably pinned to one CPU.
