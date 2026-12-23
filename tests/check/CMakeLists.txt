# The generators of docs/compliance and the like, each against a fixture.
add_test(
  NAME check.cert
  COMMAND
    ${CMAKE_COMMAND}
    -DGEN=${CMAKE_SOURCE_DIR}/scripts/generate/cert_matrix.cmake
    -DFIX=${CMAKE_CURRENT_SOURCE_DIR}/cert
    -DBIN=${CMAKE_CURRENT_BINARY_DIR}/cert -P
    ${CMAKE_CURRENT_SOURCE_DIR}/cert/check.cmake)

# scripts/check/mcdc.py against a two-condition fixture built with GCC's
# condition coverage (D-233); skips under another compiler.
find_package(
  Python3
  COMPONENTS Interpreter
  QUIET)
if(Python3_Interpreter_FOUND)
  set(_cf_py "${Python3_EXECUTABLE}")
  # Instruction-gate fixtures need Python only, not a benchmark build.
  add_test(
    NAME bench.gate
    COMMAND ${Python3_EXECUTABLE} -m unittest scripts/bench/test_gate.py
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
  # The exception must match the documented result, not just any difference.
  add_test(
    NAME check.yaml_designed
    COMMAND ${Python3_EXECUTABLE} -m unittest scripts/check/test_yaml_designed.py
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
  # D-59: check the rendered search contract without installing MkDocs.
  add_test(
    NAME check.docs_output
    COMMAND ${Python3_EXECUTABLE} -m unittest scripts/check/test_check_docs.py
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
  # L-11: the mutation report and shard dealing, on synthetic reports.
  add_test(
    NAME check.mutation
    COMMAND ${Python3_EXECUTABLE} -m unittest scripts/check/test_mutation.py
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
else()
  set(_cf_py "")
endif()
add_test(
  NAME check.mcdc
  COMMAND
    ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR}
    -DBIN=${CMAKE_CURRENT_BINARY_DIR}/mcdc -DCC=${CMAKE_C_COMPILER}
    -DCC_ID=${CMAKE_C_COMPILER_ID} -DCC_VER=${CMAKE_C_COMPILER_VERSION}
    "-DSYSROOT=${CMAKE_SYSROOT}" "-DEMULATOR=${CMAKE_CROSSCOMPILING_EMULATOR}"
    -DPY=${_cf_py} -P ${CMAKE_CURRENT_SOURCE_DIR}/mcdc/check.cmake)
add_test(
  NAME check.trace
  COMMAND
    ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR}
    -DFIX=${CMAKE_CURRENT_SOURCE_DIR}/trace
    -DBIN=${CMAKE_CURRENT_BINARY_DIR}/trace -DPY=${_cf_py} -P
    ${CMAKE_CURRENT_SOURCE_DIR}/trace/check.cmake)
# scripts/check/manual.py against a fixture manual (D-235).
add_test(
  NAME check.manual
  COMMAND
    ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR}
    -DFIX=${CMAKE_CURRENT_SOURCE_DIR}/manual
    -DBIN=${CMAKE_CURRENT_BINARY_DIR}/manual -DPY=${_cf_py} -P
    ${CMAKE_CURRENT_SOURCE_DIR}/manual/check.cmake)
# scripts/check/cwe.py against a fixture table (L-29).
add_test(
  NAME check.cwe
  COMMAND
    ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR}
    -DFIX=${CMAKE_CURRENT_SOURCE_DIR}/cwe
    -DBIN=${CMAKE_CURRENT_BINARY_DIR}/cwe -DPY=${_cf_py} -P
    ${CMAKE_CURRENT_SOURCE_DIR}/cwe/check.cmake)

# Decision D-32: probe GNU-style compilers, not MSVC or cross toolchains.
if(NOT CMAKE_CROSSCOMPILING
   AND NOT MSVC
   AND CMAKE_C_COMPILER_ID MATCHES "^(GNU|Clang|AppleClang)$")
  file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/warnings")
  add_test(
    NAME check.warning_flags
    COMMAND
      ${CMAKE_COMMAND} -G "${CMAKE_GENERATOR}"
      "-DCMAKE_MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}"
      "-DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}" "-DCF_SRC=${CMAKE_SOURCE_DIR}"
      "${CMAKE_CURRENT_SOURCE_DIR}/warnings"
    WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/warnings")
endif()

# What docs/compliance/Cwe.md says a warning refuses, and the two halves of
# gate.fmt: how many arguments, and their types. Nothing is run, so a cross
# compiler does as well; they skip where the compiler is not GCC or Clang.
add_test(
  NAME check.weaknesses
  COMMAND
    ${CMAKE_COMMAND} "-DCC=${CMAKE_C_COMPILER}" -DCC_ID=${CMAKE_C_COMPILER_ID}
    "-DFLAGS=${_CF_WARNING_FLAGS}"
    "-DBIN=${CMAKE_CURRENT_BINARY_DIR}/weaknesses" -P
    ${CMAKE_CURRENT_SOURCE_DIR}/weaknesses/check.cmake)
if(Python3_Interpreter_FOUND)
  add_test(
    NAME check.fmt
    COMMAND
      ${CMAKE_COMMAND} -E env "CC=${CMAKE_C_COMPILER}"
      "CC_ID=${CMAKE_C_COMPILER_ID}" ${Python3_EXECUTABLE} -m unittest
      scripts/check/test_formats_args.py
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
endif()
