#!/bin/sh
set -eu
cf=${1:?ConfigForge source}; cb=${2:?ConfigForge standalone build}
inc=$(find "$cf/lib" -type d -name include -printf '-I%p ')
python3 tomlpp_prepare.py
gcc -O3 -DINI_ALLOW_MULTILINE=0 -std=c17 $inc -I"$cb/generated" -Iinih -Itomlc17/src -c tomlpp_bench.c -o tomlpp_bench.o
gcc -O3 -std=c17 -DINI_ALLOW_MULTILINE=0 -c inih/ini.c -o tomlpp_inih.o
gcc -O3 -std=c17 -c tomlc17/src/tomlc17.c -o tomlpp_tomlc17.o
g++ -O3 -std=c++17 -Itomlplusplus/include -c tomlpp.cpp -o tomlpp_adapter.o
g++ tomlpp_bench.o tomlpp_inih.o tomlpp_tomlc17.o tomlpp_adapter.o "$cb/libconfigforge_serialize.a" -lm -o tomlpp_bench
