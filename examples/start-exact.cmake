# Run the G-3 example with precisely the arguments documented in the guide.
cmake_minimum_required(VERSION 3.10)
file(MAKE_DIRECTORY "${DIR}")
execute_process(
  COMMAND "${EXE}" --server.port=7000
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

# The C guide also describes defaults, range refusal and an unrelated flag.
execute_process(
  COMMAND "${EXE}"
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
  COMMAND "${EXE}" --server.port=99999
  WORKING_DIRECTORY "${DIR}"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err)
string(REPLACE "\r\n" "\n" err "${err}")
if(NOT rc STREQUAL "1"
   OR NOT out STREQUAL ""
   OR NOT err STREQUAL "server.port: 99999 is outside 1..65535\n")
  message(
    FATAL_ERROR "start range: exit ${rc}; stdout: [${out}]; stderr: [${err}]")
endif()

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
