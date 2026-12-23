# Opt-in hybrid C experiment: validate once, reuse a typed projection

Adds an experimental harness only, on the native projection evidence branch.
Eagerly verify one complete strict JSON snapshot with ConfigForge's own reader,
then publish a typed in-memory index containing three fields: server.port,
server.workers and server.timeout_ms. This is not a persisted byte-offset
index: for a few typed values, storing them directly avoids reseeking,
redecoding and retaining the document. Paths and int-only types are fixed
in this first pilot. No public API, general configuration behavior, product
default or dev change.

## Refresh contract

A caller explicitly signals a new snapshot with a monotonically increasing ID.
The input must remain stable for the duration of validation; it may be freed
after refresh. Lookups require the matching generation. A failed refresh on
a new generation invalidates the cached result; it cannot silently serve the
older value. Same-length replacement is covered. There is no watcher,
automatic mutation detection, or multi-thread synchronization in the pilot.
For production, use immutable published snapshots and bind invalidation to
the actual reload event rather than accepting user-provided identity blindly.

## Proof

24 C state assertions, plus 271 documents tested against independent expected
values and linked original-reader diagnostics (including exact reason, location,
offset and message on failure); repeated under both Release and ASan/UBSan.
Cases include old/new/failed generation, duplicate keys, parent overwrite,
missing/wrong type, escaped names, numeric extremes, malformed ignored subtrees
and randomized values with trailing corruption. Local sanitizer harness
uses the same explicit 32768 B Debug test-stack allowance and disabled
LeakSanitizer as the parent probe; no product limit changed.

## Native timings

AMD EPYC 9V74, Linux x86-64, GCC 14.2 Release, same native JSON reader and
same data. Two seeds, seven reported pairs per seed after one omitted launch;
randomized order. First CPU excludes file I/O. Baseline is single-field
selective read, hybrid builds all three typed entries, so the first pass
does slightly more work. These measurements establish similar first-pass
cost, not that one is universally faster.

| Workload | Baseline select CPU | Hybrid first CPU | Warm in-memory lookup |
| --- | ---: | ---: | ---: |
| ~33 KiB | 0.081 ms | 0.065 ms | about 2 ns |
| ~7.47 MiB plain | 13.862 ms | 13.383 ms | about 2 ns |
| ~5.86 MiB escaped | 43.925 ms | 45.380 ms | about 2 ns |

The warm result is an in-process microbenchmark of a simple typed table over
ten million lookup iterations and a verified checksum; it is not file, CLI
or network latency. No bytes read per warm query. The retained index object
is 64 bytes on this x86-64 build, not total process RSS.

## Reproduce

In the repository root on Linux, build configforge_serialize as in
../json-reading-modes-native/README.md using the private
-DCF_PROJECTION_PILOT compiler definition and a static Release build (the
commands below assume build-projection). Then:

```sh
h=evidence/2.2.0/json-reading-modes-hybrid
cc -std=c89 -pedantic -Werror -Wall -Wextra -O3 -Ibuild-projection/staged/include \
  -I. "$h/driver.c" "$h/hybrid.c" build-projection/libconfigforge_serialize.a -lm -o hyprobe
cc -std=c89 -pedantic -Werror -Wall -Wextra -O3 -Ibuild-projection/staged/include \
  -I. evidence/2.2.0/json-reading-modes-native/probe.c \
  build-projection/libconfigforge_serialize.a -lm -o oldprobe
./hyprobe test
python3 "$h/run.py"
```

LP64 is assumed by this evidence-only driver when formatting signed integers.
The source, raw trials and summaries here do not establish portability or
a production API. Integrate with an actual reload contract and deterministic
path/type requests before moving beyond the experiment.
