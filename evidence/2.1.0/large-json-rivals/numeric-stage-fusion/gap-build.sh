#!/usr/bin/env bash
set -euo pipefail
g=${GCC16_2:-"$PWD/gcc-16.2.0/bin/gcc"}
"$g" --version | head -1
echo "$g" > gcc.path
cm=${CMAKE:-cmake}
"$cm" -S src -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER="$g" \
 -DCMAKE_CXX_COMPILER="${g%/gcc}/g++" -DCMAKE_C_FLAGS_RELEASE="-O3 -g -DNDEBUG" \
 -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DLANES_ENABLE_AVX2=OFF -DCF_CODEC_VALIDATION_ONLY_EXPERIMENT=ON
"$cm" --build build --target configforge_codec -j 8
cp build/libconfigforge_serialize.a support.a
python gap-build.py "$@"
