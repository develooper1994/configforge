# go.test (M-1, D-171): the amalgamation into native/, then gofmt, go vet
# and go test in bindings/go. GOTOOLCHAIN=local: the Go found is the one
# used, and nothing is downloaded.
set(dir "${ROOT}/bindings/go")
set(ENV{GOTOOLCHAIN} "local")
set(ENV{CGO_ENABLED} "1")

function(run what)
  execute_process(
    COMMAND ${ARGN}
    WORKING_DIRECTORY "${dir}"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE out)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "go.test: ${what} failed (${rc}):\n${out}")
  endif()
  set(out "${out}" PARENT_SCOPE)
endfunction()

run("the amalgamation" "${PYTHON}" "${ROOT}/scripts/generate/amalgamate.py"
    "${ROOT}" "${dir}/native")
run("its stamp" "${PYTHON}" "${dir}/stamp.py")
get_filename_component(gobin "${GO}" DIRECTORY)
find_program(GOFMT gofmt HINTS "${gobin}")
if(GOFMT)
  run("gofmt" "${GOFMT}" -l .)
  if(NOT out STREQUAL "")
    message(FATAL_ERROR "go.test: gofmt would change:\n${out}")
  endif()
endif()
run("go vet" "${GO}" vet ./...)
set(flags -count=1)
if(RACE)
  list(APPEND flags -race)
endif()
run("go test" "${GO}" test ${flags} ./...)
message(STATUS "go.test: ${out}")
