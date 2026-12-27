# docs/Performance.md's "Lead lines" block is written by scripts/bench/lead.py from
# bench/lead.json (P-12, D-168). This fails when the committed block differs
# from what the script writes, so the lines cannot drift from the numbers.
find_package(
  Python3
  COMPONENTS Interpreter
  QUIET)
if(NOT Python3_Interpreter_FOUND)
  message("lead gate: no python, skipped")
  return()
endif()

execute_process(
  COMMAND ${Python3_EXECUTABLE} "${SRC}/scripts/bench/lead.py" --check
          "${SRC}/docs/Performance.md"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE out)
message("${out}")
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "lead gate failed")
endif()
