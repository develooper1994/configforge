#!/usr/bin/env bash
set -euo pipefail
g="$(cat gcc.path)"
xx="${g%/gcc}/g++"
"$g" -O3 -DNDEBUG -march=haswell -I rival -c rival/yyjson.c -o yyjson.o
"$xx" -std=c++17 -O3 -DNDEBUG -march=haswell -DSIMDJSON_IMPLEMENTATION_FALLBACK=1 -I rival/simd -c rival/simd/simdjson.cpp -o simd.o
for v in yy simd rapid; do
    a=()
    case "$v" in
      yy) a=(-DYY -I rival yyjson.o);;
      simd) a=(-DSIMD -I rival/simd simd.o);;
      rapid) a=(-I rival/rapid/include);;
    esac
    "$xx" -std=c++17 -O3 -DNDEBUG -march=haswell -DSIMDJSON_IMPLEMENTATION_FALLBACK=1 rival_check.cpp "${a[@]}" -o "$v-codec"
    "$xx" -std=c++17 -O3 -DNDEBUG -march=haswell -DSIMDJSON_IMPLEMENTATION_FALLBACK=1 typed-rival.cpp "${a[@]}" -o "$v-mem"
done
