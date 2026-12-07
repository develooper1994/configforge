# CFD021 reports each tracked misread (D-121).
cmake_minimum_required(VERSION 3.10)

set(work "${CMAKE_CURRENT_BINARY_DIR}")

# Guarantee: run Doctor in the fixture directory and capture its output.
function(doctor_run)
  execute_process(
    COMMAND ${DOCTOR} ${ARGN}
    WORKING_DIRECTORY "${work}"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
  set(rc
      "${rc}"
      PARENT_SCOPE)
  set(all
      "${out}${err}"
      PARENT_SCOPE)
endfunction()

# Guarantee: print Doctor's output with the failed expectation.
function(fail what)
  message("${all}")
  message(FATAL_ERROR "${what}")
endfunction()

doctor_run(lint cf_fx_misread.json)
if(NOT rc STREQUAL "0")
  fail("lint with misreads: expected exit 0, got ${rc}")
endif()
string(REGEX MATCHALL "CFD021" findings "${all}")
list(LENGTH findings count)
if(NOT count EQUAL 2
   OR NOT all MATCHES "server[.]prot"
   OR NOT all MATCHES "no key of that name is defined"
   OR NOT all MATCHES "read as text, but the key is int")
  fail("expected two CFD021 findings for the undefined key and wrong type")
endif()

doctor_run(lint cf_fx_misread.json --fail-on warning)
if(NOT rc STREQUAL "1")
  fail("lint with --fail-on warning: expected exit 1, got ${rc}")
endif()

doctor_run(lint cf_fx_prod.json)
if(NOT rc STREQUAL "0" OR all MATCHES "CFD021")
  fail(
    "expected a successful lint without CFD021 for a report without misreads")
endif()
