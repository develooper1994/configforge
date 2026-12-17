#!/bin/bash -eu
# Shared by .clusterfuzzlite/build.sh and oss-fuzz/build.sh (one place, M-18).
# Needs SRC, OUT, CC, CXX, CFLAGS and CXXFLAGS from the builder.
# The harnesses tests/fuzz builds for verify -DEXTRA=fuzz, built the same
# way (CF_FUZZ: libFuzzer, with the address and undefined-behaviour
# sanitisers) with ClusterFuzzLite's compiler and flags, and copied to
# $OUT with the deterministic fuzzer's corpora as their seeds.
# Both builder entry points invoke this file with bash, so the shebang
# options do not apply. Stop before packaging when a build step fails.
set -eu
# CF_FUZZ_SANITIZE empty: $CFLAGS carries the one sanitiser of this build.
cmake -S "$SRC/configforge" -B build -DCMAKE_BUILD_TYPE=Debug -DCF_FUZZ=ON -DCF_FUZZ_SANITIZE= \
  -DCMAKE_C_COMPILER="$CC" -DCMAKE_CXX_COMPILER="$CXX" \
  -DCMAKE_C_FLAGS="$CFLAGS" -DCMAKE_CXX_FLAGS="$CXXFLAGS" -DCF_WITH_CXX=OFF
cmake --build build --parallel "$(nproc)" --target fuzz_seeds
# fuzz_seeds writes seed_<reader>/ where it runs, as the fuzz.* tests read them.
(cd build/tests/fuzz && ./fuzz_seeds)
cmake --build build --parallel "$(nproc)"
for h in build/tests/fuzz/fuzz_*; do
  name=$(basename "$h")
  [ "$name" = fuzz_seeds ] && continue
  [ -x "$h" ] || continue
  cp "$h" "$OUT/"
  reader=${name#fuzz_}
  if [ -d "build/tests/fuzz/seed_$reader" ]; then
    (cd "build/tests/fuzz/seed_$reader" && zip -q -r "$OUT/${name}_seed_corpus.zip" .)
  fi
done
