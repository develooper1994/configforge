# CBOR and fixed-layout TLV mode equivalence

ConfigForge fa61db90a2570d1f5e19fc2675ccdb3b9fd55313 vs [libcbor v0.14.0](https://github.com/PJK/libcbor/releases/tag/v0.14.0), commit 6730c20ab487c0b4dc5fb3fea918937085355bac. Linux x86-64 AMD EPYC 9V74, GCC 14.2, static Release -O3 in one executable (libcbor Release IPO explicitly OFF). Same definite flat CBOR map, ASCII text keys and unsigned values within signed-64 range. Input sizes 24, 2,048 and 16,000 fields, six seeds, shuffled key order and integer widths. No claims about tags, nested objects, indefinite items, arbitrary UTF-8, or other validation policy.

- SAX: full decode and visit all pairs, no result tree. libcbor callbacks enforce the flat map shape and EOF in the adapter.
- DOM: full parse, retain and walk the tree in order. ConfigForge's flat owned rows represent the root object and its scalar children; libcbor uses its native DOM with richer metadata.
- Select and index: identical consumer over each full SAX parse. Selection visits every item before completing and produces one requested field. Index retains and sorts rows then performs one lookup. No claim about native projection or optimized indexes.
- 144 exact transcripts against independently constructed fixtures and 16 same-result rejection checks (truncation or trailing byte). Timings require equal count/digest. 432 randomized observations with CF A/A, per-process first parses and warm repetitions after one unmeasured warmup. CPU/wall exclude reading the file; VmHWM includes the input and process image. Diagnostic texts across implementations are not compared.
- Both CBOR libraries provide encoder APIs (ConfigForge with CF_WITH_EMIT, libcbor encoding/serialization headers); writes are **not timed here**.

## Fixed TLV

ConfigForge exposes LE and BE via `cf_tlv_codec`; fixed 1-byte tag, 2-byte length with selectable endianness (see the pilot's schema) plus typed values, unknown-tag refusal and complete validation. Neither advertises WRITE. ASN.1 BER/DER and SIMPLE-TLV are not equivalent substitutes. [libosmocore TL16V](https://downloads.osmocom.org/api/latest/libosmocore/gsm/html/group__tlv.html) is a candidate for the BE framing subset, not verified as an equivalent typed, order-preserving full-validation rival; LE equivalence is also unverified. No rival timing or win is recorded in either cell.

## Reproduce

Place pinned sources in `cf` and `libcbor`. Build standalone ConfigForge from `cf/lib/serialize` with CMake/Ninja Release into `cb`; build and install libcbor Release static with `-DCMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE=OFF` into a local `lc` prefix. Compile and run:

```sh
inc=$(find cf/lib -type d -name include -printf '-I%p ')
gcc -O3 -Wall -Wextra -Werror -std=c11 $inc -Icb/generated -Ilc/include rival.c cb/libconfigforge_serialize.a lc/lib/libcbor.a -lm -o rival
python3 run.py
python3 summary.py
```

## Results

| Warm 16,000 fields | CF ms | CF A/A ms | libcbor ms | Peak KiB CF / libcbor |
|---|---:|---:|---:|---:|
| sax | 0.689 | 0.668 | 0.401 | 1248 / 1208 |
| dom | 1.085 | 0.850 | 2.772 | 1912 / 3840 |
| select | 0.664 | 0.632 | 0.362 | 1258 / 1210 |
| index | 3.684 | 3.491 | 3.223 | 2180 / 2102 |
