# The compliance report of a release (D-153), made with a dummy version and
# checked for the two things a reader relies on. The file is removed after.
#
# -DSRC=<source root> -DOUT=<report file> -DVERSION= -DTAG= -DCOMMIT=

cmake_minimum_required(VERSION 3.10)

file(REMOVE "${OUT}")
execute_process(
  COMMAND
    "${CMAKE_COMMAND}" "-DVERSION=${VERSION}" "-DTAG=${TAG}"
    "-DCOMMIT=${COMMIT}" "-DOUT=${OUT}" -P
    "${SRC}/scripts/generate/compliance_report.cmake"
  RESULT_VARIABLE rc
  ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "the report generator failed (${rc}): ${err}")
endif()
file(READ "${OUT}" report)
file(REMOVE "${OUT}")
foreach(want IN ITEMS "What was checked" "Nothing here is a certification"
                      "${VERSION}" "${TAG}" "${COMMIT}")
  string(FIND "${report}" "${want}" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "the report lacks '${want}'")
  endif()
endforeach()
