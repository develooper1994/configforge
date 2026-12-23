# CBOR writer follow-up: TinyCBOR and combined candidates

Source pins: ConfigForge dev `72997647786e7c564c66969ecfda284769f41b8c`, libcbor 0.14.0 `6730c20ab487c0b4dc5fb3fea918937085355bac`, TinyCBOR 7.1 `da6421f2b5b91e3468c0af7265117427ea73f19e`.

## What the source says

* [libcbor](https://github.com/PJK/libcbor/blob/6730c20ab487c0b4dc5fb3fea918937085355bac/src/cbor/internal/encoders.c#L10-L93) chooses the width, checks destination capacity and writes directly. Big-endian builds can use a fixed-size memcpy for payload bytes; other builds have explicit shifts and stores. The reference driver calls the low-level API directly and copies ASCII key bytes itself. It does not build a tree, and this does not isolate the cost of ConfigForge's event and value interfaces.
* [TinyCBOR](https://github.com/intel/tinycbor/blob/da6421f2b5b91e3468c0af7265117427ea73f19e/src/cborencoder.c#L243-L340) uses a different combination: stage a big-endian 64-bit word, select only the needed suffix, then append that span once. This driver calls the public buffer encoder, including map start/end and ordinary text/number writes. It tests neither callback mode nor a buffer-only compile specialization.
* [ConfigForge](https://github.com/develooper1994/configforge/blob/72997647786e7c564c66969ecfda284769f41b8c/lib/serialize/src/cbor.c) used byte shifts into a local head and then a generic sink write. The two existing scratch changes were tested separately and stacked; no library source or default was changed here. Particularly promising next isolation: cached/prebuilt key bytes as a benchmark-only control, then compare fixed-width pack/suffix against the current head loop with all event and sink contracts held constant.

## Equal output, not identical internal work

Both peers and all candidates emit the same bytes for the same shuffled flat indefinite maps, ASCII keys and nonnegative integers. No universal codec claim. Linux x86-64 AMD EPYC 9V74, GCC 14.2, static Release, one pinned CPU, one warm-up outside measurement. 12 cohorts: 32 and 16,000 records by 3 width mixtures by 2 capacities. Tight means output bytes + one spare. Each cohort has 13 new independent seeds with 7 shuffled modes (including baseline twice), yielding 1,092 timed observations and 936 exact byte comparisons against baseline including A/A. All four ConfigForge builds also matched the entire 371-case capacity transcript (count-only and clipped canaries; nested/signed/floating/text fixtures). Competitor clipping and error interfaces differ and are not ranked. RSS figures in CSV are whole-process peaks; no memory win claimed.

16,000 records, median CPU microseconds per operation:

| Integers / capacity | Base | A/A | Direct | One byte | Both | TinyCBOR | libcbor |
|---|---:|---:|---:|---:|---:|---:|---:|
| Short / ample | 238.27 | 238.54 | 222.00 | 226.59 | 223.63 | 214.54 | 42.10 |
| Short / tight | 260.43 | 254.71 | 243.31 | 232.61 | 237.73 | 234.40 | 50.71 |
| Mixed / ample | 370.17 | 384.07 | 324.23 | 360.09 | 326.24 | 304.79 | 86.81 |
| Mixed / tight | 376.77 | 378.81 | 335.23 | 366.24 | 329.07 | 308.90 | 92.73 |
| Wide / ample | 375.37 | 391.87 | 270.07 | 366.70 | 272.76 | 216.99 | 50.26 |
| Wide / tight | 404.05 | 389.63 | 298.25 | 389.51 | 288.10 | 257.53 | 52.26 |

Paired median changes (relative to each seed's own baseline, not ratios of table medians): one-byte -9.2/-10.1% on short ample/tight; combined -17.3/-14.6% mixed; direct -29.9/-28.6% wide. Combined is not a universal winner over either component. ELF linked driver text +72 B for one-byte, +1,104 B direct, +1,056 B combined (data/BSS unchanged). This is not a final-target firmware or native ARM measurement. Keep all candidates available for profiling/portability, without merging on this study.

## Reproduce

Run in scratch with the pinned checkouts; build the four static ConfigForge Release serializers as in the parent README. Name builds b-base, b-direct, b-one, b-both with matching source dirs base/direct/one/both. The both variant applies the parent direct.patch then one-byte.patch. Build static libcbor Release (IPO off, examples off) into i-lc and static TinyCBOR Release (tools/tests/CBOR2JSON off) into i-tiny. Copy writer.c and capacity.c from the parent into the working directory, then run `bash build-writers.sh && python3 paired.py`. The TinyCBOR driver is separate to avoid public symbol collisions with libcbor. Changes from the previous run include a different randomized seed set, clocked run shape, and build environment; compare peers within this run.

Raw CSV is split to keep individual files small: concatenate paired.csv.aa through .ad in order. Only the first part includes the header.
