#!/usr/bin/env bash
set -euo pipefail
g="${NUM_CC:-$PWD/gcc16/bin/x86_64-conda-linux-gnu-gcc}"
cpp="${NUM_CXX:-$PWD/gcc16/bin/x86_64-conda-linux-gnu-g++}"
export NUM_CC="$g" NUM_CXX="$cpp"
"$g" --version | head -1
"$cpp" --version | head -1
command -v "$g" >/dev/null && command -v "$cpp" >/dev/null
# Never reuse an object produced by a different compiler or version.
rm -f simd.o yyjson.o
sed -e 's/^gcc /"$NUM_CC" /' -e 's/^g++ /"$NUM_CXX" /' -e 's/|| g++ /|| "$NUM_CXX" /' -e 's/^  g++ /  "$NUM_CXX" /' build-rivals.sh > current-rivals.sh
bash current-rivals.sh > rival-new-build.log 2>&1
python matched-latest.py
python fresh-adaptive.py > adaptive-fresh.jsonl 2> adaptive-fresh-error.log
