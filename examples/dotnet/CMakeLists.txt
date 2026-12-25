# The .NET example (docs/start/dotnet.md) through bindings/dotnet, which
# loads this build's shared library: built, then held to the page's output.
find_program(DOTNET_EXE dotnet)
if(NOT DOTNET_EXE OR CF_SINGLE_THREADED)
  message(STATUS "examples: no .NET SDK; the .NET example is not run")
  return()
endif()
add_test(
  NAME example.start_dotnet
  COMMAND
    ${CMAKE_COMMAND} "-DDOTNET=${DOTNET_EXE}" "-DROOT=${CMAKE_SOURCE_DIR}"
    "-DNATIVE=$<TARGET_FILE_DIR:configforge>"
    "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/start-run"
    "-DEXPECT_FILE=${CMAKE_CURRENT_SOURCE_DIR}/Start.expected" -P
    "${CMAKE_CURRENT_SOURCE_DIR}/start.cmake")
set_tests_properties(example.start_dotnet PROPERTIES RUN_SERIAL TRUE TIMEOUT 600)
