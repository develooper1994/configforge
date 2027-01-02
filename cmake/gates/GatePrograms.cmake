# The programs under tools/ use the public interface alone (D-345), and the check
# that says so refuses what it has to. See scripts/check/programs.py.
find_package(
  Python3
  COMPONENTS Interpreter
  QUIET)
if(NOT Python3_Interpreter_FOUND)
  message("programs gate: no python, skipped")
  return()
endif()
foreach(what --self-test "${SRC}")
  execute_process(
    COMMAND ${Python3_EXECUTABLE} "${SRC}/scripts/check/programs.py" "${what}"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE out)
  message("${out}")
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "programs gate failed")
  endif()
endforeach()
