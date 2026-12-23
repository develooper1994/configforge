#!/usr/bin/env bash
set -euo pipefail
cm=${CMAKE:-cmake};ct=${CTEST:-ctest}
cp numeric-shared.c src/lib/numeric/src/numeric.c
cp json-wide.c src/lib/serialize/src/json.c
cp toml-radixwide.c src/lib/serialize/src/toml.c
"$cm" --build build --target test_toml test_reason test_json5 test_codec_edges configforge_codec -j 7 > check-combo-build.log 2>&1
"$ct" --test-dir build --no-tests=error -R '^unit[.]test_(toml|reason|json5|codec_edges)$|^codec[.](check|convert)$' --output-on-failure > check-combo-ctest.log
find build -name configforge-codec -type f -exec '{}' convert limit-63.toml --as toml --to json --strict \; > select-63.json
python -c 'import json; r=json.load(open("select-63.json")); assert r=={"v":9223372036854775807}'
