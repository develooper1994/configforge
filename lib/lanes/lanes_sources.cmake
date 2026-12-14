# What lanes is made of, and the one option that says how much of it is
# built. Included by lib/lanes/CMakeLists.txt, and by whoever compiles the
# sources into a library of its own (ConfigForge's, under its prefix:
# cmake/ConfigForgeComponent.cmake). It reads no variable of ConfigForge's.
#
# LANES_SOURCES is every .c file, as absolute paths.

# What is compiled (D-101): `scalar`, the reference alone; `c89`, scalar and
# the word-at-a-time backend (swar.c); `all`, every backend the compiler can
# build, which is the same as c89 until the SIMD backends exist (2.4.0).
set(CF_LANES_BACKENDS
    "all"
    CACHE STRING "The backends of lanes to build: scalar, c89 or all")
set_property(CACHE CF_LANES_BACKENDS PROPERTY STRINGS scalar c89 all)
if(NOT CF_LANES_BACKENDS MATCHES "^(scalar|c89|all)$")
  message(
    FATAL_ERROR
      "CF_LANES_BACKENDS is '${CF_LANES_BACKENDS}': it is scalar, c89 or all")
endif()

set(LANES_SOURCES
    "${CMAKE_CURRENT_LIST_DIR}/src/lanes.c"
    "${CMAKE_CURRENT_LIST_DIR}/src/scalar.c"
    "${CMAKE_CURRENT_LIST_DIR}/src/swar.c")

# swar.c is always compiled (a build that globs src/, the Rust crate and the
# amalgamation, takes it whole); `scalar` defines LANES_SCALAR_ONLY, which
# makes it empty and makes lanes.c ask for nothing from it. Whoever compiles
# LANES_SOURCES adds LANES_DEFINITIONS to the target.
set(LANES_DEFINITIONS "")
if(CF_LANES_BACKENDS STREQUAL "scalar")
  set(LANES_DEFINITIONS LANES_SCALAR_ONLY=1)
endif()

# Experimental vector backend is opt-in and is not enabled by the default
# amalgamation or Rust build. CPU detection is independently removable.
option(LANES_CPU_PROBE "Build runtime CPU/OS capability detection" ON)
option(LANES_ENABLE_AVX2 "Build the experimental x86-64 AVX2 backend" OFF)
if(NOT LANES_CPU_PROBE)
  list(APPEND LANES_DEFINITIONS LANES_NO_CPU_PROBE=1)
endif()
if(LANES_ENABLE_AVX2)
  if(NOT CF_LANES_BACKENDS STREQUAL "all" OR NOT LANES_CPU_PROBE)
    message(FATAL_ERROR "AVX2 requires CF_LANES_BACKENDS=all and LANES_CPU_PROBE=ON")
  endif()
  if(NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$"
     OR NOT CMAKE_C_COMPILER_ID MATCHES "^(GNU|Clang|AppleClang)$")
    message(FATAL_ERROR "Experimental AVX2 needs x86-64 GCC or Clang")
  endif()
  include(CheckCSourceCompiles)
  check_c_source_compiles(
    "
    #include <immintrin.h>
    __attribute__((target(\"avx2,no-avx512f\")))
    static int probe(__m256i a) {
      return _mm256_movemask_epi8(_mm256_shuffle_epi8(a, a));
    }
    int main(void) { return 0; }
    "
    LANES_COMPILER_AVX2_TARGET)
  if(NOT LANES_COMPILER_AVX2_TARGET)
    message(FATAL_ERROR "Compiler cannot isolate AVX2 in targeted functions")
  endif()
  list(APPEND LANES_SOURCES "${CMAKE_CURRENT_LIST_DIR}/src/avx2.c")
  list(APPEND LANES_DEFINITIONS LANES_AVX2_EXPERIMENT=1)
endif()
