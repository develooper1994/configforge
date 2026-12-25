# The Go example (docs/start/go.md) through bindings/go, with -DCF_GO=ON:
# start.cmake writes the amalgamation the binding compiles, builds the
# program, and holds its output to the page's.
find_program(GO_EXE go)
find_package(Python3 COMPONENTS Interpreter QUIET)
if(NOT GO_EXE OR NOT Python3_Interpreter_FOUND)
  message(STATUS "CF_GO: go or Python 3 not found; the Go example is not run")
  return()
endif()
add_test(
  NAME example.start_go
  COMMAND
    ${CMAKE_COMMAND} "-DGO=${GO_EXE}" "-DPYTHON=${Python3_EXECUTABLE}"
    "-DROOT=${CMAKE_SOURCE_DIR}" "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/start-run"
    "-DEXPECT_FILE=${CMAKE_CURRENT_SOURCE_DIR}/start.expected" -P
    "${CMAKE_CURRENT_SOURCE_DIR}/start.cmake")
# It writes the amalgamation into bindings/go, as go.test does.
set_tests_properties(example.start_go PROPERTIES RUN_SERIAL TRUE TIMEOUT 600)
