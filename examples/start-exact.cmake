# Run a getting-started example and compare its complete transcript.
cmake_minimum_required(VERSION 3.10)
file(MAKE_DIRECTORY "${DIR}")
if(DEFINED EXAMPLE_PREFIX)
  execute_process(COMMAND "${CMAKE_COMMAND}" -E environment
                  RESULT_VARIABLE env_rc OUTPUT_VARIABLE env)
  if(NOT env_rc STREQUAL "0")
    message(FATAL_ERROR "Cannot enumerate the example environment")
  endif()
  string(REGEX MATCHALL "(^|\n)START_[A-Za-z0-9_]*=" keys "${env}")
  foreach(entry IN LISTS keys)
    string(REGEX MATCH "START_[A-Za-z0-9_]*" key "${entry}")
    unset(ENV{${key}})
  endforeach()
  string(REPLACE "|||" ";" prefix "${EXAMPLE_PREFIX}")
endif()
execute_process(
  COMMAND "${EXE}" ${prefix} --server.port=7000
  WORKING_DIRECTORY "${DIR}"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err)
if(NOT rc STREQUAL "0" OR NOT err STREQUAL "")
  message(FATAL_ERROR "start exit ${rc}; stderr: ${err}")
endif()
file(READ "${EXPECT_FILE}" expected)
string(REPLACE "\r\n" "\n" out "${out}")
string(REPLACE "\r\n" "\n" expected "${expected}")
if(NOT out STREQUAL expected)
  message(FATAL_ERROR "start stdout differs: [${out}] != [${expected}]")
endif()
