# Both commands write bytes, but only convert removes a failed named output.
cmake_minimum_required(VERSION 3.10)

file(MAKE_DIRECTORY "${WORK}")
file(WRITE "${WORK}/source.json" "{\"key\":1}\n")
file(WRITE "${WORK}/empty.txt" "")

function(expect_write_error target)
  execute_process(
    COMMAND "${CODEC}" ${ARGN} --out "${target}"
    WORKING_DIRECTORY "${WORK}"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
  if(NOT rc STREQUAL "2"
     OR NOT out STREQUAL ""
     OR NOT err STREQUAL "codec: cannot write ${target}\n")
    message(FATAL_ERROR "codec ${ARGN}: exit ${rc}; stdout='${out}'; stderr='${err}'")
  endif()
endfunction()

expect_write_error("empty.txt/no-file" convert source.json --to json)
expect_write_error("empty.txt/no-file" recode source.json --from windows-1254)

execute_process(
  COMMAND "${CODEC}" recode empty.txt --from windows-1254 --out empty.out
  WORKING_DIRECTORY "${WORK}"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err)
if(NOT rc STREQUAL "0"
   OR NOT out STREQUAL ""
   OR NOT err STREQUAL ""
   OR NOT EXISTS "${WORK}/empty.out")
  message(FATAL_ERROR "empty recode: exit ${rc}; stdout='${out}'; stderr='${err}'")
endif()
file(READ "${WORK}/empty.out" bytes)
if(NOT bytes STREQUAL "")
  message(FATAL_ERROR "empty recode unexpectedly wrote bytes")
endif()

# A fresh symlink under the per-test directory, never /dev/full itself.
# A short output fits in the stdio buffer, which fails when it flushes.
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux" AND EXISTS "/dev/full")
  foreach(verb convert recode)
    set(target "${verb}-full")
    file(REMOVE "${WORK}/${target}")
    execute_process(
      COMMAND "${CMAKE_COMMAND}" -E create_symlink /dev/full "${target}"
      WORKING_DIRECTORY "${WORK}"
      RESULT_VARIABLE rc)
    if(NOT rc STREQUAL "0")
      message(FATAL_ERROR "could not create the temporary output link")
    endif()
    if(verb STREQUAL "convert")
      expect_write_error("${target}" convert source.json --to json)
      if(IS_SYMLINK "${WORK}/${target}")
        message(FATAL_ERROR "convert kept its failed named output")
      endif()
    else()
      expect_write_error("${target}" recode source.json --from windows-1254)
      if(NOT IS_SYMLINK "${WORK}/${target}")
        message(FATAL_ERROR "recode removed its failed named output")
      endif()
    endif()
    file(REMOVE "${WORK}/${target}")
  endforeach()
endif()
