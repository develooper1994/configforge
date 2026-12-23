#!/bin/bash
set -eu
flags=$(grep -A5 'test_serialize.c.o:' "$1/build.ninja" | sed -n 's/^  DEFINES = //p')
incs=$(find lib -type d -name include -printf ' -I%p')
cc -std=c99 -O3 $flags $incs -I"$1/generated" "$(dirname "$0")/bench.c" "$1/libconfigforge.a" -o "$2"
