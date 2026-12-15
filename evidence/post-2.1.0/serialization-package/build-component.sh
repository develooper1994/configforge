#!/usr/bin/env bash
# Linux reference builder for the post-2.1.0 serialization component prototype.
set -euo pipefail
here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
shared=OFF
xml=OFF
while (($#)); do
  case "$1" in
    --shared) shared=ON ;;
    --xml) xml=ON ;;
    --) shift; break ;;
    -*) printf 'Unknown option: %s\n' "$1" >&2; exit 2 ;;
    *) break ;;
  esac
  shift
done
if (($# != 2)); then
  printf 'Usage: %s [--shared] [--xml] <source-repo> <new-work-directory>\n' "$0" >&2; exit 2
fi
repo=$(cd -- "$1" && pwd)
mkdir -- "$2"
work=$(cd -- "$2" && pwd)
base=47b69a50d1d529dbc9ee06028f6aab4671908c43
mkdir -- "$work/src"
git -C "$repo" archive "$base" | tar -xf - -C "$work/src"
cat "$here/component.cmake" >> "$work/src/cmake/ConfigForgeInstall.cmake"
cmake -S "$work/src" -B "$work/build" -DCMAKE_BUILD_TYPE=MinSizeRel \
  -DBUILD_SHARED_LIBS="$shared" -DCF_WITH_XML="$xml" -DCF_BUILD_TESTING=OFF \
  -DCF_BUILD_TOOLS=OFF -DCF_BUILD_EXAMPLES=OFF -DCF_EXPERIMENT_SERIALIZE_COMPONENT=ON
cmake --build "$work/build" --target configforge_serialize --parallel 4
cmake --install "$work/build" --prefix "$work/staging" --component serialization
mv -- "$work/staging" "$work/sdk"
test ! -e "$work/sdk/include/configforge/configforge.h"
test -z "$(find "$work/sdk" \( -name libconfigforge.a -o -name 'libconfigforge.so*' \) -print)"
mkdir -- "$work/consumer"
cp -- "$work/src/tests/consumer/serialize.c" "$work/consumer/main.c"
cat > "$work/consumer/CMakeLists.txt" <<'EOF'
cmake_minimum_required(VERSION 3.16)
project(serialize_consumer LANGUAGES C)
find_package(ConfigForgeSerialize CONFIG REQUIRED)
add_executable(consumer main.c)
target_link_libraries(consumer PRIVATE ConfigForgeSerialize::configforge_serialize)
set_target_properties(consumer PROPERTIES C_STANDARD 90 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
EOF
cmake -S "$work/consumer" -B "$work/consumer-build" -DCMAKE_PREFIX_PATH="$work/sdk"
cmake --build "$work/consumer-build"
"$work/consumer-build/consumer" | grep '^serialize ok: '
needed=$(readelf -d "$work/consumer-build/consumer")
if [[ "$shared" == ON ]]; then
  test -n "$(find "$work/sdk" -type f -name 'libconfigforge_serialize.so*' -print)"
  grep -Eq '\(NEEDED\).*\[libconfigforge_serialize\.so' <<< "$needed"
else
  test -n "$(find "$work/sdk" -type f -name libconfigforge_serialize.a -print)"
  test -z "$(find "$work/sdk" -name 'libconfigforge_serialize.so*' -print)"
  if grep -Eq '\(NEEDED\).*\[libconfigforge_serialize\.so' <<< "$needed"; then
    echo 'Unexpected shared serializer dependency' >&2; exit 1
  fi
fi
printf 'mode=%s xml=%s verified-sdk=%s\n' "$shared" "$xml" "$work/sdk"
