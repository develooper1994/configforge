# Check evidence against this build's CTest inventory; do not run the tests.
find_package(
  Python3
  COMPONENTS Interpreter
  QUIET)
if(NOT Python3_Interpreter_FOUND)
  message("trace gate: no python, skipped")
  return()
endif()

string(
  RANDOM
  LENGTH 16
  ALPHABET 0123456789abcdef token)
set(scratch "${BIN}/trace-gate-${token}")
file(MAKE_DIRECTORY "${scratch}")
set(inventory "${scratch}/ctest.txt")
set(fresh "${scratch}/Trace.md")
set(config "")
if(NOT "${CONFIG}" STREQUAL "")
  set(config -C "${CONFIG}")
endif()
execute_process(
  COMMAND "${CMAKE_CTEST_COMMAND}" -N ${config}
  WORKING_DIRECTORY "${BIN}"
  OUTPUT_FILE "${inventory}"
  RESULT_VARIABLE rc)
if(NOT rc STREQUAL "0")
  file(REMOVE_RECURSE "${scratch}")
  message(FATAL_ERROR "trace gate: ctest -N failed (${rc})")
endif()

set(scopes "")
if(DEFINED TRACE_SCOPES)
  set(scopes "--scopes=${TRACE_SCOPES}")
endif()
execute_process(
  COMMAND "${Python3_EXECUTABLE}" "${SRC}/scripts/check/trace.py" "${SRC}"
          --ctest "${inventory}" --out "${fresh}" --write ${scopes}
  RESULT_VARIABLE rc)
if(NOT rc STREQUAL "0")
  file(REMOVE_RECURSE "${scratch}")
  message(FATAL_ERROR "trace gate: evidence check failed")
endif()

file(READ "${SRC}/docs/compliance/Trace.md" have)
file(READ "${fresh}" want)
file(REMOVE_RECURSE "${scratch}")
string(REPLACE "\r\n" "\n" have "${have}")
if(NOT have STREQUAL want)
  message(
    FATAL_ERROR
      "docs/compliance/Trace.md is stale: save a default Linux shared build's ctest -N output and pass it to scripts/check/trace.py with --ctest and --write"
  )
endif()
