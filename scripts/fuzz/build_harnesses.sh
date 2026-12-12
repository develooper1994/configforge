#!/bin/bash -eu
# Shared by .clusterfuzzlite/build.sh and oss-fuzz/build.sh (one place, M-18).
# Needs SRC, OUT, CC, CXX, CFLAGS and CXXFLAGS from the builder.
# The harnesses tests/fuzz builds for verify -DEXTRA=fuzz, built the same
# way (CF_FUZZ: libFuzzer, with the address and undefined-behaviour
# sanitisers) with ClusterFuzzLite's compiler and flags, and copied to
# $OUT with the deterministic fuzzer's corpora as their seeds.
# Both builders run this as `bash <file>`, which reads no options from the
# #! line above, so a failed step would not stop the build: set them here.
set -eu
# CF_FUZZ_SANITIZE empty: $CFLAGS carries the one sanitiser of this build.
# CF_FUZZ_ENGINE: the builder's $LIB_FUZZING_ENGINE, so OSS-Fuzz's AFL++,
# honggfuzz and coverage builds link their own engine and keep their own
# instrumentation; ClusterFuzzLite sets it to -fsanitize=fuzzer.
cmake -S "$SRC/configforge" -B build -DCMAKE_BUILD_TYPE=Debug -DCF_FUZZ=ON -DCF_FUZZ_SANITIZE= \
  "-DCF_FUZZ_ENGINE=${LIB_FUZZING_ENGINE:-}" \
  -DCMAKE_C_COMPILER="$CC" -DCMAKE_CXX_COMPILER="$CXX" \
  -DCMAKE_C_FLAGS="$CFLAGS" -DCMAKE_CXX_FLAGS="$CXXFLAGS" -DCF_WITH_CXX=OFF
cmake --build build --parallel "$(nproc)" --target fuzz_seeds
# fuzz_seeds writes the seed_<reader> files where it runs, as the fuzz.* tests read them.
(cd build/tests/fuzz && ./fuzz_seeds)
cmake --build build --parallel "$(nproc)"
for h in build/tests/fuzz/fuzz_*; do
  name=$(basename "$h")
  [ "$name" = fuzz_seeds ] && continue
  [ -x "$h" ] || continue
  cp "$h" "$OUT/"
  reader=${name#fuzz_}
  # fuzz_seeds writes each corpus as files, seed_<reader> and
  # seed_<reader>_<kind> (seed_json_utf8, ...), not as a directory;
  # tests/fuzz writes fuzz_chain's as fuzz_chain_seed<n>.
  seeds=$(cd build/tests/fuzz && ls -d "seed_$reader" seed_"$reader"_* "$name"_seed[0-9]* 2>/dev/null | grep -v '/' || true)
  if [ -n "$seeds" ]; then
    # shellcheck disable=SC2086 # one name a word: the names have no blanks
    (cd build/tests/fuzz && zip -q -j "$OUT/${name}_seed_corpus.zip" $seeds)
  fi
done
