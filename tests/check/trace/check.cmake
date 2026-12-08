# D-234: validate synthetic decision and CTest inventories without a build.
cmake_minimum_required(VERSION 3.10)
if("${PY}" STREQUAL "")
  message("check.trace: no python, skipped")
  return()
endif()

function(trace_cleanup)
  file(REMOVE "${BIN}/Decisions.md" "${BIN}/todo.txt" "${BIN}/Trace.md")
endfunction()

function(trace_fail diagnostic)
  trace_cleanup()
  message(FATAL_ERROR "${diagnostic}")
endfunction()

function(trace expect diagnostic)
  execute_process(
    COMMAND "${PY}" "${SRC}/scripts/check/trace.py" "${SRC}" --decisions
            "${BIN}/Decisions.md" --ctest "${FIX}/ctest.txt" --todo
            "${BIN}/todo.txt" --out "${BIN}/Trace.md" ${ARGN}
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
  string(STRIP "${err}" err)
  if(NOT rc STREQUAL expect OR NOT err STREQUAL diagnostic OR NOT out STREQUAL "")
    trace_fail(
      "check.trace: expected (${expect}, '${diagnostic}'), got (${rc}, '${err}', '${out}')"
    )
  endif()
endfunction()

file(MAKE_DIRECTORY "${BIN}")
file(READ "${FIX}/Decisions.md" fixture)
configure_file("${FIX}/todo.txt" "${BIN}/todo.txt" COPYONLY)
file(WRITE "${BIN}/Decisions.md" "${fixture}")
file(REMOVE "${BIN}/Trace.md")
trace(1 "D-7: CTest has no test named unit.missing" --write)
if(EXISTS "${BIN}/Trace.md")
  trace_fail("check.trace: invalid evidence wrote the output")
endif()

string(REPLACE "unit.missing" "unit.example" fixed "${fixture}")
file(WRITE "${BIN}/Decisions.md" "${fixed}")
trace(0 "")
if(EXISTS "${BIN}/Trace.md")
  trace_fail("check.trace: validation without --write wrote the output")
endif()
trace(0 "" --write)
file(READ "${BIN}/Trace.md" first)
trace(0 "" --write)
file(READ "${BIN}/Trace.md" second)
if(NOT first STREQUAL second
   OR NOT first MATCHES "3 decisions, 2 traced to tests, 1 with none, 0 to do"
   OR NOT first MATCHES "D-2 [^\n]*\n[^\n]*D-7 [^\n]*\n[^\n]*D-10 ")
  trace_fail("check.trace: wrong trace summary or row order")
endif()
string(FIND "${first}" "Exempt \\| rationale" escaped)
if(escaped LESS 0)
  trace_fail("check.trace: an embedded pipe broke the table")
endif()

file(APPEND "${BIN}/Decisions.md" "**Tests.** `unit.example`.\n")
trace(1 "D-7: duplicate **Tests.** lines")
string(REPLACE "This is a naming convention." "Too short." short "${fixed}")
file(WRITE "${BIN}/Decisions.md" "${short}")
trace(1 "D-10: none reason must have at least 12 characters")
string(REPLACE ", " "; " malformed "${fixed}")
file(WRITE "${BIN}/Decisions.md" "${malformed}")
trace(1 "D-2: malformed **Tests.** line")

file(WRITE "${BIN}/Decisions.md" "${fixed}")
file(WRITE "${BIN}/todo.txt" "D-7\n")
trace(1 "D-7: stale to-do entry (already has a **Tests.** line)")
file(APPEND "${BIN}/Decisions.md" "\n## D-8 — Not yet traced\n")
file(REMOVE "${BIN}/todo.txt")
trace(1 "D-8: missing **Tests.** line and not in the to-do list")
file(WRITE "${BIN}/todo.txt" "D-8\n")
trace(0 "" --write)
file(READ "${BIN}/Trace.md" pending)
if(NOT pending MATCHES "4 decisions, 2 traced to tests, 1 with none, 1 to do"
   OR NOT pending MATCHES "Not yet traced [^\n]*to do")
  trace_fail("check.trace: to-do decision was not rendered")
endif()
trace_cleanup()
