# The benchmark: not a test, not a gate, not built by default.
#
#   cmake -B build-bench -DCMAKE_BUILD_TYPE=Release -DCF_BUILD_BENCH=ON
#   cmake --build build-bench --target cf_bench && build-bench/bench/cf_bench
#
#   build-bench/bench/cf_bench docs [--large]     large documents (P-1)
#   build-bench/bench/cf_bench docs-same          the same records in every format
#                                                 are the same values (X-15)
#   build-bench/bench/cf_bench ways               events, tree, stream, lazy
#                                                 and in situ, over JSON and
#                                                 CBOR (M-17)
#   build-bench/bench/cf_bench lanes              the word backend of lanes
#                                                 against its scalar loops (P-2)
#   build-bench/bench/cf_bench lanes-simd         SSE2 or NEON forms of four of
#                                                 its operations, against both
#                                                 (P-13)
#   build-bench/bench/cf_bench --emit-docs <dir>  the documents as files, which
#                                                 bench/compare/ reads (P-1b)
#   build-bench/bench/cf_bench replace <dir> [n]  n replaces of a 4 KiB file,
#                                                 for hyperfine (F-6)
#   build-bench/bench/cf_many_files make|read|load|write <dir> [n]
#                                                 many small files, for
#                                                 hyperfine and strace (F-7)
#
# Release, or the numbers are the debug build's. The comparison with other
# libraries is bench/compare/, a CMake project of its own that this one never
# adds: nothing fetched for it can reach this build.
add_definitions(-DCF_INTERNAL_API=1)
# lanes is compiled in unprefixed, so that `cf_bench lanes` measures the
# library as a program would use it (lanes.c, P-2).
include(${CMAKE_SOURCE_DIR}/lib/lanes/lanes_sources.cmake)
add_executable(cf_bench bench.c lanes.c lanes_simd.c ${LANES_SOURCES})
target_compile_definitions(cf_bench PRIVATE ${LANES_DEFINITIONS})
target_include_directories(cf_bench
                           PRIVATE ${CMAKE_SOURCE_DIR}/lib/lanes/include)
target_link_libraries(cf_bench PRIVATE configforge configforge_doctor)
set_target_properties(
  cf_bench
  PROPERTIES C_STANDARD 90
             C_STANDARD_REQUIRED ON
             C_EXTENSIONS OFF)
configforge_apply_warnings(cf_bench)

# Many small files, the conf.d case (F-7): run under hyperfine and strace,
# so it times nothing itself.
add_executable(cf_many_files many_files.c)
target_link_libraries(cf_many_files PRIVATE configforge)
set_target_properties(
  cf_many_files
  PROPERTIES C_STANDARD 90
             C_STANDARD_REQUIRED ON
             C_EXTENSIONS OFF)
configforge_apply_warnings(cf_many_files)

# `cf_bench live-get` needs threads; a build without them prints a skip.
find_package(Threads QUIET)
if(CMAKE_USE_PTHREADS_INIT AND NOT CF_SINGLE_THREADED)
  target_compile_definitions(cf_bench PRIVATE CF_BENCH_PTHREADS=1)
  target_link_libraries(cf_bench PRIVATE Threads::Threads)
endif()

# What `lanes-simd` measures answers as the loops do.
add_test(NAME bench.lanes_simd COMMAND cf_bench lanes-simd --check)

# One content in every format, whose speeds the page compares (X-15).
add_test(NAME bench.same COMMAND cf_bench docs-same)

# The documents are the ones committed (bench/docs-1mib.fnv).
add_test(
  NAME bench.docs
  COMMAND
    ${CMAKE_COMMAND} -DBENCH=$<TARGET_FILE:cf_bench>
    -DEXPECT=${CMAKE_CURRENT_SOURCE_DIR}/docs-1mib.fnv
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/docs-1mib -P
    ${CMAKE_SOURCE_DIR}/scripts/bench/check_docs.cmake)
