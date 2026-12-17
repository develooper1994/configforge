# CBOR head writes: remove staging only where worth the code size

Baseline ConfigForge dev 72997647786e7c564c66969ecfda284769f41b8c; benchmark reference libcbor v0.14.0 6730c20ab487c0b4dc5fb3fea918937085355bac. Linux x86-64 AMD EPYC 9V74, GCC 14.2 static Release, native one-core randomized paired measurements with A/A. All processors, validation semantics and API compatibility remain requirements; neither candidate is in dev.

## What changed in the scratch variants

- direct.patch: reserved head bytes are written directly only if the entire head and the sink's spare terminating byte fit; count-only and clipped destinations still use the original staging and sink path. No write skips the bound proof or changes output endian order.
- one-byte.patch: a small (<24) argument already fits in its first CBOR byte; put that byte through the existing bounded putc rather than staging a one-byte array. All other heads are unchanged. This is independent of the direct variant.

## Measurements

Identical generated flat indefinite maps, ASCII names, unsigned integers, exact output bytes. 48 mixed pairs on fresh seeds 92–99; 144 additional exact pairs on isolated small/wide integer shapes and loose/exact-plus-spare capacity; 216 final hold-outs across three compiled variants with different seeds. The separate capacity driver agrees for every capacity from zero through full length + 2 (371 cases with canaries), including counting mode, clipped output, signed/unsigned width boundaries, two finite float encode paths and escaped reference text. Time uses an equal sink size for the same fixture, with prep outside the timed block. These are still matched application-work timings rather than a pure head-store microbenchmark.

| Large warm fixture | baseline CPU ms | A/A | direct | one-byte | libcbor |
| --- | ---: | ---: | ---: | ---: | ---: |
| Mixed integers, ample buffer | .415 | .417 | .362 | not in this sweep | .131 |
| Wide unsigned, ample, final hold-out | .429 | .443 | .340 | .424 | .108 |
| Wide unsigned, exact + spare, final hold-out | .410 | .386 | .314 | .394 | .110 |
| Small unsigned, ample, final hold-out | .304 | .315 | .279 | .248 | .076 |
| Small unsigned, exact + spare, final hold-out | .327 | .254 | .261 | .251 | .080 |

The direct path has a repeatable benefit for wide heads (not a statement about all CBOR), but costs +1,104 B in GNU size linked text. The one-byte path adds +72 B and helps one short-integer corpus, but the tight-buffer A/A spread does not give a general win. No credible peak process RSS change. libcbor still leads equivalent writes. Next weigh code footprint on constrained ARM, and a held-out corpus containing non-flat rows, negative numbers, and text-heavy inputs before any default change.

## Reproduce

Build the pinned ConfigForge standalone serializer at cf/lib/serialize into b, static Release. Build/install pinned libcbor into lc, Release static with release IPO off. Independently apply the two scratch patches to separate copies, do not stack. Link each writer and capacity harness with the headers and artifacts shown below, building each named binary against its corresponding serializer variant. For measure.py use writer-initial.c; for holdout.py and held-smallhead.py use writer.c. The data-generation changes merely allow independent seeds, select integer widths, and optionally set tighter capacity before timing.

```sh
inc=$(find cf/lib -type d -name include -printf '-I%p ')
gcc -O3 -std=c11 -Wall -Wextra -Werror $inc -Ib/generated -Ilc/include writer.c \
  b/libconfigforge_serialize.a lc/lib/libcbor.a -lm -o writer-base
gcc -O3 -std=c11 -Wall -Wextra -Werror $inc -Ib/generated capacity.c \
  b/libconfigforge_serialize.a -lm -o capacity-base
# Repeat using the "direct" and "onebyte" suffixes; compare capacity stdout byte-for-byte.
python3 measure.py
python3 holdout.py
python3 held-smallhead.py
```

See heads.csv, holdout.csv and held-smallhead.csv for CPU, wall and peak process RSS. The reported text sizes were collected from the same final driver.
