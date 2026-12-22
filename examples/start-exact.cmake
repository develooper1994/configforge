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

# All guides describe defaults and range refusal.
execute_process(
  COMMAND "${EXE}" ${prefix}
  WORKING_DIRECTORY "${DIR}"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE default_out
  ERROR_VARIABLE err)
string(REPLACE "\r\n" "\n" default_out "${default_out}")
if(NOT rc STREQUAL "0"
   OR NOT err STREQUAL ""
   OR NOT default_out MATCHES "^server[.]port = 8080\n")
  message(
    FATAL_ERROR
      "start default: exit ${rc}; stdout: [${default_out}]; stderr: [${err}]")
endif()

execute_process(
  COMMAND "${EXE}" ${prefix} --server.port=99999
  WORKING_DIRECTORY "${DIR}"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err)
string(REPLACE "\r\n" "\n" err "${err}")
set(range_diagnostic "server.port: 99999 is outside 1..65535\n")
if(DEFINED EXAMPLE_PREFIX)
  string(REGEX MATCH "server[.]port: 99999 is outside 1[.][.]65535\n$"
               actual_range "${err}")
else()
  set(actual_range "${err}")
endif()
if(NOT rc STREQUAL "1"
   OR NOT out STREQUAL ""
   OR NOT actual_range STREQUAL range_diagnostic)
  message(
    FATAL_ERROR "start range: exit ${rc}; stdout: [${out}]; stderr: [${err}]")
endif()

if(DEFINED EXAMPLE_PREFIX)
  # Only the binding guides use the application's environment source.
  set(ENV{START_SERVER__PORT} 9090)
  foreach(case IN ITEMS env cli)
    if(case STREQUAL "cli")
      set(arg --server.port=7000)
      set(port 7000)
    else()
      unset(arg)
      set(port 9090)
    endif()
    execute_process(
      COMMAND "${EXE}" ${prefix} ${arg}
      WORKING_DIRECTORY "${DIR}"
      RESULT_VARIABLE rc
      OUTPUT_VARIABLE out
      ERROR_VARIABLE err)
    string(REPLACE "\r\n" "\n" out "${out}")
    if(NOT rc STREQUAL "0"
       OR NOT err STREQUAL ""
       OR NOT out MATCHES "^server[.]port = ${port}\n")
      message(
        FATAL_ERROR
          "start ${case}: exit ${rc}; stdout: [${out}]; stderr: [${err}]")
    endif()
  endforeach()
  return()
endif()

# Only the C guide promises that an unrelated flag is ignored.
execute_process(
  COMMAND "${EXE}" --server.unknown=7
  WORKING_DIRECTORY "${DIR}"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err)
string(REPLACE "\r\n" "\n" out "${out}")
if(NOT rc STREQUAL "0"
   OR NOT err STREQUAL ""
   OR NOT out STREQUAL default_out)
  message(
    FATAL_ERROR
      "start unknown flag: exit ${rc}; stdout: [${out}]; stderr: [${err}]")
endif()
