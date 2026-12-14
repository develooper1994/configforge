#!/usr/bin/env bash
set -euo pipefail
for t in $(seq 1 60); do
 if grep -q '"stage": "summary", "case": "long"' shared-e2e.jsonl 2>/dev/null || test -s shared-e2e-error.log; then break; fi
 sleep 1
done
test -s shared-diff.json
cp numeric-shared.c src/lib/numeric/src/numeric.c
cp json-shared.c src/lib/serialize/src/json.c
CMAKE=/workspace/scratch/c300e74ebcb8/configforge-ci-speed-tools/venv/lib/python3.12/site-packages/cmake/data/bin/cmake
"$CMAKE" --build build --target test_codec_edges test_json5 test_toml test_reason configforge_codec -j 5 > qualify-build.log 2>&1
"${CMAKE%/cmake}/ctest" --test-dir build --no-tests=error -R '^unit.test_(codec_edges|json5|toml|reason)$|^codec\.(check|convert)$' --output-on-failure | tee qualify-ctest.log
