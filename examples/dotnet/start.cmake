# example.start_dotnet: the program of docs/start/dotnet.md, built and run.
cmake_minimum_required(VERSION 3.10)
set(ENV{DOTNET_CLI_TELEMETRY_OPTOUT} 1)
set(ENV{DOTNET_NOLOGO} 1)
set(ENV{CONFIGFORGE_NATIVE_DIR} "${NATIVE}")

file(MAKE_DIRECTORY "${DIR}")
execute_process(
  COMMAND "${DOTNET}" build "${ROOT}/examples/dotnet" --nologo
          -p:RestoreLockedMode=true --artifacts-path "${DIR}/artifacts"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE out)
if(NOT rc STREQUAL "0")
  message(FATAL_ERROR "example.start_dotnet: the build failed (${rc}):\n${out}")
endif()

set(EXE "${CMAKE_COMMAND}")
set(EXAMPLE_PREFIX
    "-E|||env|||${DOTNET}|||exec|||${DIR}/artifacts/bin/Example/debug/start.dll")
include("${ROOT}/examples/start-exact.cmake")
