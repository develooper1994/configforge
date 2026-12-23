#!/usr/bin/env bash
set -euo pipefail
cm=${CMAKE:-cmake}
ct=${CTEST:-ctest}
cp numeric-shared.c src/lib/numeric/src/numeric.c
for v in exponent merged; do
 cp "json-$v.c" src/lib/serialize/src/json.c
 "$cm" --build build --target test_codec_edges test_json5 test_toml test_reason configforge_codec -j 7 > "$v-ctest-build.log" 2>&1
 "$ct" --test-dir build --no-tests=error -R '^unit.test_(codec_edges|json5|toml|reason)$|^codec\.(check|convert)$' --output-on-failure > "$v-ctest.log"
done
