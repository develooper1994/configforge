#!/usr/bin/env bash
# Run from a scratch directory with the evidence tree at E, a configured
# latest GCC/G++ in gcc.path, and pristine 392629ed product worktree at src.
set -euo pipefail
here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
cmake_exe=${CMAKE:-cmake}
g=$(cat gcc.path)
test "$(git -C src rev-parse HEAD)" = 392629ed6b0db3a57bf08cb5dec13270787b725b
test "$(git -C rival/rapid rev-parse HEAD)" = f54b0e47a08782a6131cc3d60f94d038fa6e0a51
grep -E '^(d2d58|ef803|f2287|c2bd7)' "$here/cursor-environment.txt" | sha256sum -c
"$g" --version | grep -F '16.2.0' 
git -C src restore --source=092904669ef57947b0969e01f2ea4096e5c75d84 -- \
  lib/serialize/src/json.c tools/codec/CMakeLists.txt tools/codec/detect.c
git -C src apply "$PWD/E/numeric-trial.patch"
python E/fuse.py
python E/lazy.py
python E/followup/escape.py
cp E/number-micro/interval.py .
python E/number-micro/wide.py
python E/number-micro/prefix.py
cp src/lib/numeric/src/numeric.c numeric-prefix.c
python E/number-micro/digits-swar.py
cp src/lib/numeric/src/numeric.c numeric-digits.c
python E/adaptive-current/adaptive.py
python E/adaptive-current/short-path.py
python E/pair-fusion/fuse-short-json.py
python E/shared-lexical/fuse-shared-json.py
python E/evolution-lexer/lexer-variants.py
python "$here/array-cursor.py"
"$cmake_exe" -S src -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER="$g" \
  -DCMAKE_CXX_COMPILER="${g%/gcc}/g++" -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
  -DLANES_ENABLE_AVX2=OFF -DCF_CODEC_VALIDATION_ONLY_EXPERIMENT=ON
"$cmake_exe" --build build --target configforge_codec -j4
cp build/libconfigforge_serialize.a support.a
cp E/measure.c E/rival_check.cpp E/shared-lexical/typed-rival.cpp \
  E/pair-fusion/memory-stage.cpp E/evolution-lexer/lexer-diff.cpp .
ln -s numeric-shared.c numeric-combined.c
ln -s numeric-shared.c numeric-cursor.c
sed "s/('fused','shared','ready','strictspace','combined','localcolumn')/('shared','combined','cursor')/" \
  E/evolution-lexer/build-lexer.py > build-cursor.py
python build-cursor.py
bash E/shared-lexical/build-shared-rivals.sh
python "$here/cursor-diff.py"
python "$here/cursor-e2e.py" > trial-a.jsonl
python "$here/cursor-e2e.py" > trial-b.jsonl
python "$here/cursor-score.py" trial-a.jsonl trial-b.jsonl
