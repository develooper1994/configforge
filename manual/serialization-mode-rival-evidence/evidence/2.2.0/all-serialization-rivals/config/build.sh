#!/bin/sh
set -eu
cf=${1:?ConfigForge source}; cb=${2:?ConfigForge standalone build}
inc=$(find "$cf/lib" -type d -name include -printf '-I%p ')
gcc -O3 -DINI_ALLOW_MULTILINE=0 -std=c17 $inc -I"$cb/generated" -Iinih -Itomlc17/src     bench.c inih/ini.c tomlc17/src/tomlc17.c "$cb/libconfigforge_serialize.a" -lm -o bench
