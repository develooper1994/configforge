# CBOR, INI, Properties, and fixed-layout TLV pilots

Source: ConfigForge dev `f74779ccee4a4ada01e7b74e91ede6dcbad031cb5`.
GCC/G++ 14.2.0 Release `-O3 -DNDEBUG`, Debian 13 x86-64, Linux 6.18.64,
AMD EPYC 9V74, container exposed logical CPUs 0–8 and about 9.7 GiB
MemTotal (not a dedicated machine or a footprint measurement). Each
runner is pinned to one logical CPU and other work may share the host.
The linked serialization component is the exact dev built-in YAML profile,
with its hosted 4096 stack-budget setting, and `_POSIX_C_SOURCE=200809L`.
Product defaults and release tests were not changed.

| Workload | ConfigForge | Matched baseline(s) | What it means |
| --- | ---: | ---: | --- |
| CBOR definite text-key map, 2,600 i64/text entries, warmed CPU | 1.06–1.13 ms | TinyCBOR 1.16–1.26 ms; libcbor 1.52–1.54 ms | Faster on these flat definite maps only. TinyCBOR validates then walks; libcbor creates and walks a reusable DOM. |
| INI one section, 2,600 text entries, warmed CPU | 0.93–0.96 ms | inih 1.72–1.76 ms | Same normalized keys/values, no INI dialect extensions. |
| Java Properties 2,600 ASCII text entries, warmed wall | 1.16–1.66 ms | OpenJDK 4.71–4.83 ms | Cross-runtime comparison, not a native parser ranking; JVM and allocator/GC effects are not isolated. |
| TLV 8,192 typed records, warmed CPU | 0.43–0.47 ms | 0.022–0.024 ms fixed-layout reader | The specialized reference is much faster, but lacks generic layout handling, callback dispatch and error positions. It is a ceiling, not a rival product. |

Ranges are two dataset medians (not confidence bounds); all raw pairs are
included rather than filtering best runs. CBOR, INI, and Properties each
have two independent seeds and small/large shapes. Flat maps are
materialized and sorted into the same output, after verifying byte-for-byte
canonical receipts against the independent generator. CBOR separates
integer from text, INI preserves section/key prefixes, and Java uses
`Properties.load(Reader)` to match input decoding. File reads, exact
receipt writing and JVM startup are not measured. Java's first raw timing
field is **main-thread CPU**, not total process CPU; compare wall only for
that row. JVM runs warm up 55 parses, so these are not startup results.
Raw samples include both CPU and wall for the native runs.

TLV independently verifies 8,192 ordered type/value outputs per seed and
endianness (32,768 records total). Two-byte tag/length words,
UINT32 or BOOL payload, paired alternating order, 11 pairs per mode and
64 iterations per sample. FNV-1a is an input fingerprint only; output
parity uses all bytes, not its hash.

Not compared: CBOR indefinite items, tags, non-text keys, nonfinite values,
duplicate checking or malformed UTF-8 handling; INI arrays/index rules,
properties interpolation/non-ASCII performance, generic TLV validation
and diagnostics outside the selected layout. No cross-target correctness,
peak RSS, shipping or broad superiority claim.

## Reproduce

- [inih r63](https://github.com/benhoyt/inih/releases/tag/r63)
  `611ab51f8dd7ec583543815b0de693495045fbf8`
  (ini.c Git blob `d0f950d87e0106f11bae82efca242f29d824fad8`);
  default fixed line buffer with first-error refusal enabled.
- [TinyCBOR 7.1](https://github.com/intel/tinycbor/releases/tag/v7.1)
  `da6421f2b5b91e3468c0af7265117427ea73f19e`.
- [libcbor 0.15.1](https://github.com/PJK/libcbor/releases/tag/v0.15.1)
  `c93dd003c7460b19cef70404e466b236927934c3`.
- OpenJDK 21.0.13.1, Debian build 21.0.13.1+2-1-deb13u1,
  `-Xms32m -Xmx128m -Xbatch`.

Unpack pinned native rivals into `inih/`, `tiny/`, `libcb/` and
build the latter two at Release into `tiny-build/`, `libcb-build/`.
Configure the exact ConfigForge source, with Release and
`CMAKE_EXPORT_COMPILE_COMMANDS=ON`; build `configforge_serialize`.
Then, in the directory with these scripts:

```sh
python3 compile_cf.py /build/cf flat.cpp configforge
cc -O3 -DNDEBUG -DINI_STOP_ON_FIRST_ERROR=1 -Iinih -c inih/ini.c -o inih.o
c++ -O3 -DNDEBUG -std=c++17 -DP_INIH -Iinih flat.cpp inih.o -o inih-bin
c++ -O3 -DNDEBUG -std=c++17 -DP_TINY -Itiny/src -Itiny-build flat.cpp tiny-build/libtinycbor.a -o tiny-bin
c++ -O3 -DNDEBUG -std=c++17 -DP_LIBCB -Ilibcb/src -Ilibcb-build -Ilibcb-build/src flat.cpp libcb-build/src/libcbor.a -o libcbor-bin
java -m jdk.compiler/com.sun.tools.javac.Main Props.java
taskset -c 2 python3 suite.py . ini 741100
taskset -c 3 python3 suite.py . cbor 741100
taskset -c 4 python3 suite.py . properties 741100
# Repeat those with seed 709851.
python3 compile_cf.py /build/cf tlv.c tlv
taskset -c 4 ./tlv 741100
taskset -c 4 ./tlv 709851
```

Raw results: [CBOR A](cbor-a.jsonl), [B](cbor-b.jsonl); [INI A](ini-a.jsonl),
[B](ini-b.jsonl); [Properties A](properties-a.jsonl), [B](properties-b.jsonl);
[TLV A](tlv-a.csv), [B](tlv-b.csv). JSONL samples are ordered pairs
`[cpu_ns, wall_ns]`. TLV CSV columns after the input fingerprint header
are endianness, pair ID, reference CPU ms and ConfigForge CPU ms.
