cmake_minimum_required(VERSION 3.10)

# Fixture metadata exercises target/threshold rules without requiring an SDK.
function(
  check_arm
  name
  arch
  version
  value
  code
  diagnostic)
  set(measured "${WORK}/${name}.txt")
  file(WRITE "${measured}"
       "tool|${arch}|GNU ${version}|MinSizeRel|1234567|2026-01-01\n"
       "base|default|12000\noff|CF_WITH_INI|${value}\nprofile|minimal|10000\n")
  execute_process(
    COMMAND "${CMAKE_COMMAND}" -DCHECK=ON "-DBASELINE=${baseline}"
            "-DMEASURED=${measured}" -P "${SRC}/scripts/check/sizes.cmake"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error)
  if(NOT result EQUAL code OR NOT "${output}${error}" MATCHES "${diagnostic}")
    message(FATAL_ERROR "${name}: exit ${result}: ${output}${error}")
  endif()
endfunction()

file(MAKE_DIRECTORY "${WORK}")
set(baseline "${WORK}/arm.txt")
file(WRITE "${baseline}"
     "tool|arm|GNU 14.2.1|MinSizeRel|1234567|2026-01-01\n"
     "base|default|12000\noff|CF_WITH_INI|1000\nprofile|minimal|10000\n")
check_arm(
  close
  arm
  14.2.1
  1020
  0
  "")
check_arm(
  growth
  arm
  14.2.1
  1050
  1
  "CF_WITH_INI[^\n]*1000[^\n]*1050")
check_arm(
  wrong_target
  x86_64
  14.2.1
  1000
  1
  "target")
check_arm(
  wrong_compiler
  arm
  15.2.1
  1000
  1
  "compiler")
