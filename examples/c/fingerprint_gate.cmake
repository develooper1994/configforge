# The gate, driven as its comment says.
#
#   cmake -DEXE=<fingerprint_gate> -DCASE=ok|refused -P fingerprint_gate.cmake
cmake_minimum_required(VERSION 3.10)

function(gate want_rc want_text)
  execute_process(
    COMMAND "${EXE}" ${ARGN}
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
  if(NOT rc EQUAL want_rc OR NOT out MATCHES "${want_text}")
    message(FATAL_ERROR "${ARGN}: exit ${rc}, not ${want_rc}: ${out}${err}")
  endif()
  set(out
      "${out}"
      PARENT_SCOPE)
endfunction()

gate(0 "^sha256:[0-9a-f]+\n$")
string(STRIP "${out}" approved)
if(CASE STREQUAL "ok")
  gate(0 "approved, starting on port 8080" "${approved}")
else()
  gate(3 "refused" "${approved}" --server.port=9000)
  gate(3 "refused" "sha256:00")
endif()
