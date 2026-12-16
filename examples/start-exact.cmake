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
