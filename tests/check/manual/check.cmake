# D-235: scripts/check/manual.py against a fixture manual, without a build.
cmake_minimum_required(VERSION 3.10)
if("${PY}" STREQUAL "")
  message("check.manual: no python, skipped")
  return()
endif()

function(manual_cleanup)
  file(REMOVE "${BIN}/manual.md")
endfunction()

function(manual_fail diagnostic)
  manual_cleanup()
  message(FATAL_ERROR "${diagnostic}")
endfunction()

function(manual expect diagnostic)
  execute_process(
    COMMAND "${PY}" "${SRC}/scripts/check/manual.py" "${FIX}" --ctest
            "${FIX}/ctest.txt" --manual "${BIN}/manual.md"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
  string(STRIP "${err}" err)
  if(NOT rc STREQUAL expect
     OR NOT err STREQUAL "${diagnostic}"
     OR NOT out STREQUAL "")
    manual_fail(
      "check.manual: expected (${expect}, '${diagnostic}'), got (${rc}, '${err}', '${out}')"
    )
  endif()
endfunction()

file(MAKE_DIRECTORY "${BIN}")
file(READ "${FIX}/manual.md" fixture)
file(WRITE "${BIN}/manual.md" "${fixture}")
manual(
  1
  "manual.md:6: missing path: missing/path.md
manual.md:7: CTest has no test named unit.absent")

string(REPLACE "missing/path.md" "real.md" fixed "${fixture}")
file(WRITE "${BIN}/manual.md" "${fixed}")
manual(1 "manual.md:7: CTest has no test named unit.absent")

string(REPLACE "unit.absent" "check.example" fixed "${fixed}")
file(WRITE "${BIN}/manual.md" "${fixed}")
manual(0 "")

manual_cleanup()
