# Strict UBSan: intentional unsigned arithmetic

Baseline: `08161c4b498bbd582dffb66a5bfc131476d82dfb` (dev).
Linux x86-64, Debian 13, Clang 19.1.7, libstdc++ 14, CMake 4.5.1, Ninja.
The existing `ubsan-strict` preset was used for all builds.

1. Unchanged dev stopped while generating `gen_contract.c`. The index
   refactor moved the FNV-1a multiplication from `index_hash` to
   `index_hash_extend`, but the named exception did not follow it.
   The prime multiplication is modulo 2^64 by definition.
2. Moving the existing exception unblocked code generation. The lane
   tests then reported the unsigned carry out of the highest byte of the
   eight-digit validation word and truncation of the pairing product.
   Both are intentional operations in `swar_digits8`; its scalar
   dispatch and acceptance rules did not change.
3. The patch moves one exception and adds one function under the
   existing `unsigned-integer-overflow` group only. It changes no
   production code, thresholds, test inputs, workflow, or other check.
   A separate program doing `ULONG_MAX + 1UL` outside these functions
   still reported the overflow and exited nonzero with this ignorelist.

In this sandbox LeakSanitizer aborts under ptrace; retry with
`LSAN_OPTIONS=detect_leaks=0` for local runs only. Do not apply this to
GitHub. The hosted full-tier run (Clang 21, Ubuntu) remains necessary.

`gen.c`, `gen.cpp`, `unit.test_define`, `unit.test_keyspace` and the
deterministic lane corpus passed. The local full run still reports
libstdc++ 14's `std::format` sentinel conversion and denies local
Unix-domain socket operations in `doctor.pull` and `example.serve`.
These are not waived in this patch. No end-to-end hosted pass or
performance change is claimed.
