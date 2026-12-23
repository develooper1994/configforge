# Reload sidecar identity: first native experiment

This isolated strict C89 harness drives the actual ConfigForge cf_live API
with a real JSON file. It pairs its typed projection with a held cf_config
reference in a controlled single thread. It does **not** integrate a sidecar
into the product's publish path and does not change defaults or dev.

## Findings

- Moving one space changed the position of the port token while preserving
  file length and effective configuration values. Reload returned
  CF_LIVE_UNCHANGED, kept the numeric generation, and did not invoke the
  public swap callback, but installed a different immutable cf_config.
  Applying the old four-byte range to the new bytes yielded " 710" instead
  of "7103" in this fixture. Range bounds and file length were both unchanged.
- The experimental binding refused the old index for the newly acquired
  object, while the older pinned reader kept reading its own snapshot.
  Removing the identity check deliberately makes the regression test fail.
- A malformed reload left the serving object and generation unchanged.
  A later successful reload served the new value. In approval mode, the
  pending object did not borrow the serving object's index. After approval
  the new object got its own index. Acquired readers outlived cf_live_close.

49 checks passed in native static Release and in the local ASan/UBSan
run. Existing unit.test_live also passed in the Release build. The sanitizer
harness used a larger Debug-only stack report ceiling (32768 bytes) and
disabled LeakSanitizer in this environment; no change to the production ceiling.
No speed or portable-platform claims; this was correctness first.

## Reproduce

From repository root on Linux:

```sh
cmake -S . -B build-projection -DBUILD_SHARED_LIBS=OFF \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_FLAGS=-DCF_PROJECTION_PILOT
cmake --build build-projection --target configforge configforge_serialize test_live
base=evidence/2.2.0/json-reading-modes-hybrid
src=evidence/2.2.0/json-reading-modes-reload/test-reload.c
cc -std=c89 -pedantic -Wall -Wextra -Werror -O3 -I. -I"$base" \
  -Ibuild-projection/staged/include "$src" "$base/hybrid.c" \
  build-projection/libconfigforge.a build-projection/libconfigforge_serialize.a \
  -pthread -lm -o test-reload
scratch=$(mktemp -d)
./test-reload "$scratch/input.json"
ctest --test-dir build-projection -R '^unit.test_live$' --output-on-failure
```

A product candidate must construct the sidecar from the same captured input
as the pending configuration, then publish them together; acquiring a config
and reopening the path independently is not safe. Test concurrent readers,
approval/rollback and failure injection before claiming production readiness.
