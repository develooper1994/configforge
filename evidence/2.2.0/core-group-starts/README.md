# Reuse sorted group starts in the common resolver

Base `e554a6ef9bc19d32c631a40ffc0e44f85e09b4c1`. This change affects the
shared keyspace after format decoding, not the JSON, TOML, YAML or other
grammars. It does not change ABI, byte order, hashing, allocation size
or precedence. The sort still uses the same two aligned pointer
buffers and the same comparator. After sorting, its inactive buffer
retains group-start pointers, allowing the resolver to stop at the
next candidate identity rather than comparing the key bytes again.

**Invariants independently checked:** the arena requests are disjoint
and remain live; the merge output and spare buffer swap after every
completed pass, so odd, even, and zero passes use distinct buffers.
Equal keys are contiguous, every sorted candidate address is unique,
and the stored next-group address refers to a record whose address
does not change while linking outcomes. The final group safely stops
at the sorted record count. The separate TOML source-order caller asks
for no spare buffer and keeps its permutation and ordering semantics.
Reviewer model checked 9,840 small three-valued key patterns.

The native regression includes record counts 1, 3, 5, 9, 17 and 33,
shared-prefix keys, newest-first ties, and a rejected-only final group.
A portable fixed-arena test measures header and pointer-buffer cost
on the build under test and constrains each of the two sort allocations
and the subsequent entries allocation separately. It asserts that no
partial group is visible after any refusal.

The earlier isolated [project-wide experiment](https://github.com/develooper1994/configforge/tree/620f5ce4da4d1c72a6b342ff13e6da5b50a6d84f/evidence/2.2.0/project-wide-pass)
contains reproducible paired timing and exact receipts: 192 comparable
cases (168 valid, 24 rejected); 454,176 to 413,217 byte-comparison
calls (40,959 removed) for 8,192 keys with four candidates each; same
arena use. Short unique-key resolver CPU medians were 16.15% and 13.68%
lower in two native x86-64 cohorts. Whole-file effects were smaller;
QEMU is not a timing claim and Cachegrind is not hardware telemetry.

Local native and cross builds use GCC 14.2. Exact targeted validation:
ARMv7 ELF32 little-endian and PPC64 ELF64 big-endian via QEMU user
10.0.13; native ASan/UBSan keyspace and TOML source-order tests (leak
scanning disabled in this sandbox). All allocators and test limits use
the default profiles. No narrowing of record counts or pointers.
