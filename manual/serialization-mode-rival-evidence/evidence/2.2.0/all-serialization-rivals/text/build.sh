#!/usr/bin/env bash
set -euo pipefail
cf=${1:?ConfigForge checkout path at fa61db90 (or set CF_REV separately)}
b=${BUILD_DIR:-/tmp/cf-rival-text-build}
test "$(git -C "$cf" rev-parse HEAD)" = "${CF_REV:-fa61db90a2570d1f5e19fc2675ccdb3b9fd55313}"
cmake -S "$cf/lib/serialize" -B "$b" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCF_WITH_XML=ON
cmake --build "$b" -j2
mapfile -t dirs < <(find "$cf/lib" -type d -name include)
inc=(); for dir in "${dirs[@]}"; do inc+=("-I$dir"); done
gcc -O3 -std=c11 -Wall -Wextra -Werror "${inc[@]}" -I"$b/generated" native.c "$b/libconfigforge_serialize.a" -lexpat -l:libxml2.so.2 -lm -o native
