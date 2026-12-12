# The Go binding's tests (M-1, D-171), under -DCF_GO=ON. Nothing is built
# here: go test compiles the package, the amalgamation with it. test.cmake
# writes the amalgamation into native/ first, then checks gofmt and go vet
# and runs go test, with the race detector where Go has one for cgo.
find_program(GO_EXE go)
find_package(Python3 COMPONENTS Interpreter)
if(NOT GO_EXE OR NOT Python3_Interpreter_FOUND)
  message(
    STATUS "CF_GO: go or Python 3 not found; the Go binding is not tested")
  return()
endif()
set(race OFF)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" OR CMAKE_SYSTEM_NAME STREQUAL "Darwin")
  set(race ON)
endif()
add_test(
  NAME go.test
  COMMAND
    ${CMAKE_COMMAND} -DGO=${GO_EXE} -DPYTHON=${Python3_EXECUTABLE}
    -DROOT=${CMAKE_SOURCE_DIR} -DRACE=${race} -P
    ${CMAKE_CURRENT_SOURCE_DIR}/test.cmake)
# go writes the amalgamation and its build cache: one run at a time.
set_tests_properties(go.test PROPERTIES RUN_SERIAL TRUE TIMEOUT 600)
