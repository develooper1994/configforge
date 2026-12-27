# Run a documented example and compare its whole output with the file the
# documentation quotes (scripts/check/start.py compares the page with it).
#
#   cmake -DEXE=<program> -DDIR=<dir> -DEXPECT_FILE=<file> [-DARGS="a|||b"]
#         [-DINPUTS="path|||path"] [-DSET="NAME=value|||..."] -P exact.cmake
#
# DIR is emptied, and INPUTS are copied into it, so that a program that
# writes a file starts from the same one every time.
cmake_minimum_required(VERSION 3.10)

file(REMOVE_RECURSE "${DIR}")
file(MAKE_DIRECTORY "${DIR}")
string(REPLACE "|||" ";" inputs "${INPUTS}")
foreach(input ${inputs})
  file(COPY "${input}" DESTINATION "${DIR}")
endforeach()
string(REPLACE "|||" ";" sets "${SET}")
foreach(entry ${sets})
  string(FIND "${entry}" "=" at)
  string(SUBSTRING "${entry}" 0 ${at} name)
  math(EXPR at "${at} + 1")
  string(SUBSTRING "${entry}" ${at} -1 value)
  set(ENV{${name}} "${value}")
endforeach()
string(REPLACE "|||" ";" args "${ARGS}")
execute_process(
  COMMAND "${EXE}" ${args}
  WORKING_DIRECTORY "${DIR}"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err)
if(NOT rc STREQUAL "0" OR NOT err STREQUAL "")
  message(FATAL_ERROR "exit ${rc}; stdout: [${out}]; stderr: [${err}]")
endif()
file(READ "${EXPECT_FILE}" expected)
string(REPLACE "\r\n" "\n" out "${out}")
string(REPLACE "\r\n" "\n" expected "${expected}")
if(NOT out STREQUAL expected)
  message(FATAL_ERROR "output differs: [${out}] != [${expected}]")
endif()
