# Hybrid candidate: publish the effective scalar cache with its snapshot

This is a temporary C89 integration patch and POSIX test, not a production
change. It consumes three distinct integers from the final resolved candidate
after ordinary file parsing, restart-key preservation and the accept callback.
There is no second JSON scan, path reopen, or separate cache object to publish.
The optional fixed-size values live inside the same private config object; the
existing live pointer swap and reference counting publish and retain both.
Querying this intentionally limited private cache reports absent/type mismatch
with a false result, and never substitutes a cache value from another snapshot.
The normal getters and their instrumentation remain unchanged. This pilot does
not cache source spans; it holds the existing full resolved ConfigForge snapshot.

A directed test rewrites the file in the check callback after ordinary parsing:
the accepted candidate still exposes the original captured values, and only
the next reload exposes the new file. Other tests cover quiet replacement,
malformed input, builder allocation refusal, a veto, approval, restart values,
rollback, and pinned readers remaining valid after the owner closes. In 180
publications with four simultaneous readers, each obtained snapshot agreed
with its own cache, while an older snapshot remained pinned.

- GCC 14.2 x86-64 Linux Release: 10,294,339 consistent read cycles in one run;
  the existing live unit test also passed (214 checks).
- ASan/UBSan: 3,748,647 consistent read cycles in one run. This is not a
  race-detector result or proof of complete schedule coverage. Leak detection
  was disabled. Local sanitizer-only library-build stack ceiling: 32768.
- A separate sanitized build of the existing live unit binary was stopped
  by its existing 2048-byte Debug test-frame warning; the library and the new
  harness did build and run under the sanitizers. Its ordinary Release unit
  test passed. Cycle counts are stress-coverage observations, not timings.

## Reproduce

From repository root, in an isolated checkout of this commit:

```sh
p=evidence/2.2.0/json-reading-modes-publish
git apply "$p/live-pilot.patch"
cmake -S . -B build-hybrid -DBUILD_SHARED_LIBS=OFF \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_FLAGS=-DCF_HYBRID_LIVE_PILOT
cmake --build build-hybrid --target configforge test_live
cc -std=c89 -pedantic -Wall -Wextra -Werror -O3 -Ibuild-hybrid/staged/include \
  "$p/test-publish.c" build-hybrid/libconfigforge.a -pthread -lm -o test-publish
scratch=$(mktemp -d)
timeout 60 ./test-publish "$scratch/input.json"
ctest --test-dir build-hybrid -R '^unit.test_live$' --output-on-failure
```

## Outstanding, before the single comparison

Keep DOM, SAX, validating projection and range-index reads as four standalone
baselines ([draft PR #291](https://github.com/develooper1994/configforge/pull/291)).
Compare those with the typed JSON selector cache and a bounded lazy span
candidate on exactly the same request. Evaluate this effective-config candidate
in its own end-to-end panel against normal resolved snapshot reads; raw codec
runs cannot skip priorities, restart rules or policy while claiming to deliver
the same work. Account for both generations' retained input, allocations and
build costs before keeping a text-span path. No performance verdict yet.
