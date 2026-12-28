# `--max-depth <n>` (D-330): a document of more levels is refused with its place, by
# every command that reads one, and a number past the build's says how to get there.
#
#   -DCODEC=<the program>  -DWORK=<a directory of its own>
#   -DJSON=ON|OFF

if(NOT JSON)
  message(STATUS "skipped: json is not in this build")
  return()
endif()
file(REMOVE_RECURSE ${WORK})
file(MAKE_DIRECTORY ${WORK})
file(WRITE ${WORK}/deep.json "{\"a\": {\"b\": {\"c\": 1}}}\n")

# run(<exit> <text the output has> <arg>...)
function(run want text)
  execute_process(
    COMMAND ${CODEC} ${ARGN}
    WORKING_DIRECTORY ${WORK}
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE out)
  string(FIND "${out}" "${text}" at)
  if(NOT rc EQUAL want OR at LESS 0)
    message(FATAL_ERROR "codec ${ARGN}\nexit ${rc}, not ${want}, or without '${text}':\n${out}")
  endif()
endfunction()

run(0 "deep.json: ok" check deep.json --max-depth 3)
run(1 "deep.json:1:13: the document nests deeper than 2 levels" check deep.json --max-depth 2)
run(1 "reason: depth" check deep.json --max-depth 2)
run(1 "deeper than 2 levels" check --jobs 2 deep.json deep.json --max-depth 2)
run(0 "a.b.c" dump deep.json --max-depth 3)
run(1 "deeper than 2 levels" dump deep.json --max-depth 2)
if(EMIT)
  run(0 "\"c\": 1" format deep.json --max-depth 3)
  run(1 "deeper than 1 levels" format deep.json --max-depth 1)
  run(1 "the output:3:10: the document nests deeper than 2 levels" format deep.json --max-write-depth 2)
  run(0 "\"c\": 1" format deep.json --max-write-depth 3 --max-depth 4)
endif()
run(2 "-DCF_MAX_DEPTH" check deep.json --max-depth 99999)
run(2 "--max-depth takes" check deep.json --max-depth 0)
run(2 "" check deep.json --max-depth)
file(REMOVE_RECURSE ${WORK})
