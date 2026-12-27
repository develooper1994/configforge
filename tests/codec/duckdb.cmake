# `convert --to sql --dialect duckdb` (Q-12, D-324), run by DuckDB: its Python package,
# of the Python that CF_TEST_DUCKDB names, or of python3 where that has it.
#
#   -DCODEC=<the program>  -DWORK=<a directory of its own>  -DJSON=ON|OFF  -DREAL=ON|OFF

cmake_minimum_required(VERSION 3.10)

if(NOT JSON OR NOT REAL)
  message(STATUS "skipped: needs JSON and reals")
  return()
endif()
set(python python3)
if(NOT "$ENV{CF_TEST_DUCKDB}" STREQUAL "")
  set(python "$ENV{CF_TEST_DUCKDB}")
endif()
execute_process(
  COMMAND ${python} -c "import duckdb"
  RESULT_VARIABLE rc
  OUTPUT_QUIET ERROR_QUIET)
if(NOT rc EQUAL 0)
  if(NOT "$ENV{CF_TEST_DUCKDB}" STREQUAL "")
    message(FATAL_ERROR "CF_TEST_DUCKDB names a Python without DuckDB")
  endif()
  message(STATUS "skipped: no DuckDB for Python here")
  return()
endif()
file(REMOVE_RECURSE ${WORK})
file(MAKE_DIRECTORY ${WORK})
execute_process(
  COMMAND ${python} -B ${CMAKE_CURRENT_LIST_DIR}/duckdb_run.py ${CODEC}
          ${CMAKE_CURRENT_LIST_DIR}/data ${WORK}
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE out)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "${out}")
endif()
message(STATUS "${out}")
