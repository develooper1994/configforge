# docs/Layout.md's table of the helpers the readers write for themselves is
# made by scripts/generate/helpers.py from docs/Codemap.md and
# scripts/generate/helpers.txt (X-18, D-150). This fails when the committed
# table differs, or when helpers.txt names a function the Codemap does not
# list. Skipped when there is no Python.
find_package(
  Python3
  COMPONENTS Interpreter
  QUIET)
if(NOT Python3_Interpreter_FOUND)
  message("helpers gate: no python, skipped")
  return()
endif()

execute_process(
  COMMAND ${Python3_EXECUTABLE} "${SRC}/scripts/generate/helpers.py" --check
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE out)
message("${out}")
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "helpers gate failed")
endif()
