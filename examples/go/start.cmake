# example.start_go: the program of docs/start/go.md, built and run.
cmake_minimum_required(VERSION 3.10)
# The Go found is the one used, and nothing is downloaded.
set(ENV{GOTOOLCHAIN} "local")
set(ENV{GOFLAGS} "-mod=mod")
set(ENV{GOPROXY} "off")
set(ENV{CGO_ENABLED} "1")

function(run what dir)
  execute_process(
    COMMAND ${ARGN}
    WORKING_DIRECTORY "${dir}"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE out)
  if(NOT rc STREQUAL "0")
    message(FATAL_ERROR "example.start_go: ${what} failed (${rc}):\n${out}")
  endif()
endfunction()

file(MAKE_DIRECTORY "${DIR}")
set(binding "${ROOT}/bindings/go")
run("the amalgamation" "${binding}" "${PYTHON}"
    "${ROOT}/scripts/generate/amalgamate.py" "${ROOT}" "${binding}/native")
run("its stamp" "${binding}" "${PYTHON}" "${binding}/stamp.py")
run("go vet" "${ROOT}/examples/go" "${GO}" vet ./...)
run("go build" "${ROOT}/examples/go" "${GO}" build -o "${DIR}/start.exe" .)

set(EXE "${CMAKE_COMMAND}")
set(EXAMPLE_PREFIX "-E|||env|||${DIR}/start.exe")
include("${ROOT}/examples/start-exact.cmake")
