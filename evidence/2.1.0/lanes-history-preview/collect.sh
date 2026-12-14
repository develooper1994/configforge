#!/usr/bin/env bash
set -euo pipefail
export LC_ALL=C
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)
src=$(cd "${1:?pass repository checkout}" && pwd -P)
out=${2:?pass output filename}
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
flags=(-std=c89 -O2 -Wall -Wextra -Werror)
lib="$src/lib/lanes"
srcs=("$lib/src/scalar.c" "$lib/src/swar.c" "$lib/src/lanes.c")
(
 cd "$scratch"
 gcc "${flags[@]}" --coverage -I"$lib/include" "$here/probe.c" "${srcs[@]}" -o audit
 ./audit audit > audit.txt
 gcov --json-format audit-swar.gcno >/dev/null
 gcc "${flags[@]}" -DLANES_SCALAR_ONLY=1 -I"$lib/include" "$here/probe.c" "${srcs[@]}" -o absent
 set +e
 ./absent audit > absent.txt
 status=$?
 set -e
 test "$status" = 77
 gcc "${flags[@]}" -I"$lib/include" "$here/probe.c" "${srcs[@]}" -o speed
 ./speed time > speed.txt
 python3 "$here/receipt.py" collect "$src" "$here" .
) > "$out"
python3 "$here/receipt.py" validate "$out"
