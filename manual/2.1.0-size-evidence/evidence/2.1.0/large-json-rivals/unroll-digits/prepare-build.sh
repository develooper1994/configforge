#!/usr/bin/env bash
set -euo pipefail
g=${GCC16_2:-"$PWD/gcc-16.2.0/bin/gcc"}
"$g" --version | head -1
echo "$g" > gcc.path
cm=${CMAKE:-cmake}
"$cm" -S src -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER="$g" -DCMAKE_CXX_COMPILER="${g%/gcc}/g++" -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DLANES_ENABLE_AVX2=OFF -DCF_CODEC_VALIDATION_ONLY_EXPERIMENT=ON
"$cm" --build build --target configforge_codec -j 8
cp build/libconfigforge_serialize.a support.a
cp E/measure.c E/rival_check.cpp E/shared-lexical/typed-rival.cpp E/pair-fusion/memory-stage.cpp E/evolution-lexer/lexer-diff.cpp .
python unroll-digits.py
ln -s numeric-shared.c numeric-unroll0.c
ln -s numeric-shared.c numeric-unroll4.c
ln -s numeric-shared.c numeric-unroll8.c
sed "s/('fused','shared','ready','strictspace','combined','localcolumn')/('shared','unroll0','unroll4','unroll8')/" E/evolution-lexer/build-lexer.py > build-unroll.py
python build-unroll.py
