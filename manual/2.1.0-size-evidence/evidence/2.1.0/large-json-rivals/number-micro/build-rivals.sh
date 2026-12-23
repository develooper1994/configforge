#!/usr/bin/env bash
set -euo pipefail
gcc -O3 -DNDEBUG -march=haswell -I rival -c rival/yyjson.c -o yyjson.o
g++ -std=c++17 -O3 -DNDEBUG -march=haswell -DSIMDJSON_IMPLEMENTATION_FALLBACK=1 -DYY -I rival speed.cpp yyjson.o -o yy-micro
g++ -std=c++17 -O3 -DNDEBUG -march=haswell -DSIMDJSON_IMPLEMENTATION_FALLBACK=1 -DRAPID -I rival/rapid/include speed.cpp -o rapid-micro
test -s simd.o || g++ -std=c++17 -O3 -DNDEBUG -march=haswell -DSIMDJSON_IMPLEMENTATION_FALLBACK=1 -I rival/simd -c rival/simd/simdjson.cpp -o simd.o
for pair in SIMD:simd SIMD_SWAR:simdswar SIMD_BOUNDED:simdbounded; do
  extra=(); if [ "${pair%:*}" = SIMD_SWAR ]; then extra=(-DSIMDJSON_BUILTIN_IMPLEMENTATION=fallback); fi
  g++ -std=c++17 -O3 -DNDEBUG -march=haswell -DSIMDJSON_IMPLEMENTATION_FALLBACK=1 "${extra[@]}" -D"${pair%:*}" -I rival/simd speed.cpp simd.o -o "${pair#*:}-micro"
done
mkdir -p rival/simd-count
cp rival/simd/simdjson.h rival/simd-count/
python - <<'PY'
from pathlib import Path
p=Path('rival/simd-count/simdjson.h')
s=p.read_text()
for ns in ('namespace haswell','namespace fallback'):
    i=s.index(ns+' {\nnamespace numberparsing {')
    i=s.index('static simdjson_inline uint32_t parse_eight_digits_unrolled(',i)
    i=s.index('{',i)+1
    s=s[:i]+'\n  ++::simd_digit_hits;'+s[i:]
p.write_text('extern unsigned long long simd_digit_hits;\n'+s)
PY
for pair in SIMD:simd SIMD_SWAR:simdswar SIMD_BOUNDED:simdbounded; do
  extra=(); if [ "${pair%:*}" = SIMD_SWAR ]; then extra=(-DSIMDJSON_BUILTIN_IMPLEMENTATION=fallback); fi
  g++ -std=c++17 -O3 -DNDEBUG -march=haswell -DSIMDJSON_IMPLEMENTATION_FALLBACK=1 "${extra[@]}" -D"${pair%:*}" -DCOUNT_SIMD_TEST -I rival/simd-count speed.cpp simd.o -o "${pair#*:}-count"
done
