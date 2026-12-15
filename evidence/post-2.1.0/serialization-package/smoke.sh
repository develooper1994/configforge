#!/usr/bin/env bash
set -eu
src="$(pwd)"
mkdir -p witness/legacy witness/modular
for mode in legacy modular; do
  cp tests/consumer/serialize.c "witness/$mode/main.c"
  cat >"witness/$mode/CMakeLists.txt" <<'EOF'
cmake_minimum_required(VERSION 3.16)
project(serialize_install_consumer C)
if(USE_COMPONENT_PACKAGE)
  find_package(ConfigForgeSerialize CONFIG REQUIRED)
  set(codec ConfigForgeSerialize::configforge_serialize)
  if(TARGET ConfigForge::configforge)
    message(FATAL_ERROR "full resolver imported by standalone package")
  endif()
else()
  find_package(ConfigForge CONFIG REQUIRED COMPONENTS serialize)
  set(codec ConfigForge::configforge_serialize)
endif()
add_executable(witness main.c)
target_link_libraries(witness PRIVATE ${codec})
set_target_properties(witness PROPERTIES C_STANDARD 90 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
EOF
done
cmake -S witness/legacy -B witness/legacy/out -DCMAKE_PREFIX_PATH="$src/full" >legacy.log 2>&1
cmake --build witness/legacy/out >>legacy.log 2>&1
witness/legacy/out/witness
cp -a full full-minus-main
find full-minus-main -name libconfigforge.a -delete
if cmake -S witness/legacy -B witness/legacy/missing -DCMAKE_PREFIX_PATH="$src/full-minus-main" >missing.log 2>&1; then
  echo "expected legacy export to reject a missing resolver archive" >&2; exit 1
fi
grep -A5 -B2 'libconfigforge.a' missing.log | head -12
cmake --install build --prefix "$src/isolated" --component serialization >component.log 2>&1
mv isolated relocated
test -f relocated/lib/libconfigforge_serialize.a
test ! -e relocated/lib/libconfigforge.a
test ! -e relocated/lib/pkgconfig/configforge.pc
test ! -e relocated/lib/cmake/ConfigForge/ConfigForgeConfig.cmake
test ! -e relocated/include/configforge/configforge.h
cmake -S witness/modular -B witness/modular/out -DUSE_COMPONENT_PACKAGE=ON -DCMAKE_PREFIX_PATH="$src/relocated" >component-consumer.log 2>&1
cmake --build witness/modular/out >>component-consumer.log 2>&1
witness/modular/out/witness
export PKG_CONFIG_PATH="$src/relocated/lib/pkgconfig"
cc -std=c89 -pedantic $(pkg-config --cflags configforge_serialize) witness/modular/main.c $(pkg-config --libs --static configforge_serialize) -o witness/pc
witness/pc
ls -l full/lib/libconfigforge.a relocated/lib/libconfigforge_serialize.a | awk '{print $9,$5}'
du -sb full relocated | sed "s|$src/||"
