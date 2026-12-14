#!/usr/bin/env bash
set -euo pipefail
cm=${CMAKE:-cmake};ct=${CTEST:-ctest}
# JSON candidates are tested against the exact parent with the shared number core.
cp numeric-shared.c src/lib/numeric/src/numeric.c
for v in early9 early19; do
  cp "json-$v.c" src/lib/serialize/src/json.c
  "$cm" --build build --target test_codec_edges test_json5 test_toml test_reason configforge_codec -j 7 > "$v-ctest-build.log" 2>&1
  "$ct" --test-dir build --no-tests=error -R '^unit.test_(codec_edges|json5|toml|reason)$|^codec\.(check|convert)$' --output-on-failure > "$v-ctest.log"
done
# TOML pass is isolated from the integer experimental JSON path.
cp json-both.c src/lib/serialize/src/json.c
for v in shift radix; do
  cp "toml-$v.c" src/lib/serialize/src/toml.c
  "$cm" --build build --target test_codec_edges test_json5 test_toml test_reason configforge_codec -j 7 > "$v-ctest-build.log" 2>&1
  "$ct" --test-dir build --no-tests=error -R '^unit.test_(codec_edges|json5|toml|reason)$|^codec\.(check|convert)$' --output-on-failure > "$v-ctest.log"
done
