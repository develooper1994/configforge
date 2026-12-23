# CBOR remaining gap: one bounds check for key header and bytes

Baseline is the previous *experimental* sd encoder on ConfigForge dev 72997647786e7c564c66969ecfda284769f41b8c, not released dev. libcbor 0.14.0 at 6730c20ab487c0b4dc5fb3fea918937085355bac uses typed input and still does less abstraction; equal bytes here do not establish equivalent general libraries.

Diagnostic variants: event = existing callback with cf_value; direct-call = a noinline wrapper to the same scalar routine still using cf_value; typed = a noinline integer-only hook using the same text and integer writers, not a product API. These perturb code generation and do not uniquely measure pure indirect-call cycles. Event-path candidate key fuses a key shorter than 24 bytes; key8 also handles 24–255 in the same buffer regime. Both reuse the actual payload memcpy; they remove duplicate sink bookkeeping, intermediate staging for the head, and separate calls on the fast path. Key header and payload must both fit, with the spare byte; otherwise use the original bounded writer. Value escaping, event contract, encoding order and defaults are unchanged. All new code is experimental evidence only.

Linux x86-64 AMD EPYC 9V74, GCC 14.2, static Release, one pinned CPU, randomized order and A/A. 2,028 timings, 1,716 complete byte-for-byte comparisons including A/A. 24 + 32 additional full clipped/count-only transcripts across eight seeded short/long maps, plus all 889 capacities for explicit lengths 0/1/22/23/24/25/254/255/256 and original 371 nested/signed/float/text cases matched across sd, key and key8. Same clip prefix, counted size, and canaries. No ARM, BE or end-to-end runtime validation yet. ELF linked benchmark +544 B text for key8 vs sd (data/BSS unchanged); large case median peak RSS essentially unchanged, process-wide.

On 16k rows, key8 paired median CPU lower by 53–58% for 8–23 byte keys and 71–72% for 24–83 byte keys over two new seed series and both capacities. Key shorter-only variant helps short keys but not long. Typed diagnostic shaved 2–17% depending on case; changing call route alone did not account for the main gap. These percentages use per-seed ratios; below are sample CPU medians in ms, not the ratios used above.

| 16k ample | event | typed diagnostic | key8 | libcbor |
|---|---:|---:|---:|---:|
| short keys, series 1 | 0.430 | 0.370 | 0.180 | 0.123 |
| short keys, series 2 | 0.423 | 0.363 | 0.197 | 0.133 |
| long keys, series 1 | 0.935 | 0.884 | 0.261 | 0.164 |
| long keys, series 2 | 0.984 | 0.856 | 0.257 | 0.167 |

libcbor is still ahead in these exact-byte cases; remaining gap with the second candidate is about 1.4–1.7× in measured large cohort medians. No source change to dev. Next run real ARM/BE correctness for the combined two candidates, native per-platform runtime where available, and held-out nested/text-rich all-types benchmarks. Do not change the public API to chase the typed diagnostic.

Reproduce with pinned static Release builds. Run build.sh with sibling cf and lc trees (see previous suffix report). First python3 run.py then move trials.csv to first.csv; then apply key8.py to a clean copy of the key source tree, configure/source key8/lib/serialize in b-key8, and build/link it like key. Run python3 run-key8.py for the second panel. Compile boundary.c against each archive as with the original capacity.c, compare full stdout. Raw CSV fragments first-* and second-* concatenate in alphabetical order per series. Each group starts with one header.

