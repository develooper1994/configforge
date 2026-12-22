# Every cell of the CWE table names something that exists (D-253). The tests
# are checked against this build's CTest inventory; they are not run.
find_package(
  Python3
  COMPONENTS Interpreter
  QUIET)
if(NOT Python3_Interpreter_FOUND)
  message("cwe gate: no python, skipped")
  return()
endif()

string(
  RANDOM
  LENGTH 16
  ALPHABET 0123456789abcdef token)
set(scratch "${BIN}/cwe-gate-${token}")
file(MAKE_DIRECTORY "${scratch}")
set(inventory "${scratch}/ctest.txt")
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
  message(FATAL_ERROR "cwe gate: ctest -N failed (${rc})")
endif()

execute_process(
  COMMAND "${Python3_EXECUTABLE}" "${SRC}/scripts/check/cwe.py" "${SRC}"
          --ctest "${inventory}"
  RESULT_VARIABLE rc)
file(REMOVE_RECURSE "${scratch}")
if(NOT rc STREQUAL "0")
  message(FATAL_ERROR "cwe gate: the CWE table has a fault")
endif()
