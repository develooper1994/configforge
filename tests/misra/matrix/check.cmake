# The generator of docs/compliance/Matrix.md, run on a three-rule fixture (one
# rule clean, one backlog, one not checked) and compared with the page it must
# write (D-152). CMake only, in every profile and on every platform.
#
# -DSRC=<source root> -DWORK=<scratch directory>

cmake_minimum_required(VERSION 3.10)

set(here "${SRC}/tests/misra/matrix")
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
execute_process(
  COMMAND
    "${CMAKE_COMMAND}" "-DRULES=${here}/rules.txt" "-DRECORD=${here}/record.txt"
    "-DOUT=${WORK}/matrix.md" -P "${SRC}/scripts/generate/misra_matrix.cmake"
  RESULT_VARIABLE rc
  ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "the generator failed (${rc}): ${err}")
endif()
file(READ "${WORK}/matrix.md" have)
file(READ "${here}/expected.md" want)
string(REPLACE "\r" "" have "${have}")
string(REPLACE "\r" "" want "${want}")
if(NOT have STREQUAL want)
  message(FATAL_ERROR "the page differs from tests/misra/matrix/expected.md:\n"
                      "${have}")
endif()

# A record line for a rule the inventory lacks fails the generator by name.
file(WRITE "${WORK}/bad.txt"
     "tool | cppcheck | 2.19\n9.9 | lib/x.c | 1 | backlog | why\n")
execute_process(
  COMMAND
    "${CMAKE_COMMAND}" "-DRULES=${here}/rules.txt" "-DRECORD=${WORK}/bad.txt"
    "-DOUT=${WORK}/bad.md" -P "${SRC}/scripts/generate/misra_matrix.cmake"
  RESULT_VARIABLE rc
  ERROR_VARIABLE err)
# CMake wraps diagnostics using their full path, including between words.
string(REGEX REPLACE "[ \t\r\n]+" " " diagnostic "${err}")
if(rc EQUAL 0 OR NOT diagnostic MATCHES "R[.]9[.]9 is not in ")
  message(FATAL_ERROR "an unknown rule in the record passed (${rc}): ${err}")
endif()
file(REMOVE_RECURSE "${WORK}")
