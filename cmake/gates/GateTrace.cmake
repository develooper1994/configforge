# Check evidence against this build's CTest inventory; do not run the tests.
find_package(
  Python3
  COMPONENTS Interpreter
  QUIET)
if(NOT Python3_Interpreter_FOUND)
  message("trace gate: no python, skipped")
  return()
endif()

set(inventory "${BIN}/trace-ctest.txt")
set(fresh "${BIN}/Trace.md")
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
  message(FATAL_ERROR "trace gate: ctest -N failed (${rc})")
endif()

execute_process(
  COMMAND "${Python3_EXECUTABLE}" "${SRC}/scripts/check/trace.py" "${SRC}"
          --ctest "${inventory}" --out "${fresh}" --write
  RESULT_VARIABLE rc)
if(NOT rc STREQUAL "0")
  message(FATAL_ERROR "trace gate: evidence check failed")
endif()

file(READ "${SRC}/docs/compliance/Trace.md" have)
file(READ "${fresh}" want)
string(REPLACE "\r\n" "\n" have "${have}")
if(NOT have STREQUAL want)
  message(
    FATAL_ERROR
      "docs/compliance/Trace.md is stale: run python scripts/check/trace.py . --ctest ${inventory} --write"
  )
endif()
