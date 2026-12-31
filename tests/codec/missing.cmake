# `--missing error|warn|ignore` of the commands that read several files (D-332): only
# what is not there is left out, and never all of it.
#
#   -DCODEC=<the program>  -DWORK=<a directory of its own>
#   -DJSON=ON|OFF  -DEMIT=ON|OFF

if(NOT JSON)
  message(STATUS "skipped: json is not in this build")
  return()
endif()
file(REMOVE_RECURSE ${WORK})
file(MAKE_DIRECTORY ${WORK})
file(WRITE ${WORK}/a.json "{\"a\": 1}\n")
file(WRITE ${WORK}/b.json "{\"b\": 2}\n")
file(WRITE ${WORK}/bad.json "{\"b\": }\n")

# run(<exit> <in standard output> <in standard error> <arg>...); "-": it is empty.
function(run want out err)
  execute_process(
    COMMAND ${CODEC} ${ARGN}
    WORKING_DIRECTORY ${WORK}
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE o
    ERROR_VARIABLE e)
  foreach(s out err)
    string(SUBSTRING ${s} 0 1 c)
    if("${${s}}" STREQUAL "-")
      if(NOT "${${c}}" STREQUAL "")
        message(FATAL_ERROR "${ARGN}: ${s} is not empty:\n${${c}}")
      endif()
    else()
      string(FIND "${${c}}" "${${s}}" at)
      if(at EQUAL -1)
        message(FATAL_ERROR "${ARGN}: no '${${s}}' in ${s}:\n${${c}}")
      endif()
    endif()
  endforeach()
  if(NOT rc EQUAL want)
    message(FATAL_ERROR "${ARGN}: exit ${rc}, not ${want}\n${o}${e}")
  endif()
endfunction()

run(2 "a.json: ok" "cannot read no.json" check a.json no.json)
run(2 "a.json: ok" "cannot read no.json" check a.json no.json --missing error)
run(0 "a.json: ok" "no.json is not there; it is left out" check a.json no.json
    --missing warn)
run(0 "a.json: ok" - check a.json no.json --missing ignore)
# A build without threads takes one job.
execute_process(COMMAND "${CODEC}" check --jobs 2 none ERROR_VARIABLE jobs_err OUTPUT_QUIET)
if(NOT jobs_err MATCHES "this build has no threads")
  run(0 "a.json: ok" - check a.json no.json --missing ignore --jobs 4)
endif()
run(1 "bad.json" "reason: syntax" check a.json bad.json no.json --missing ignore)
run(2 - "none of the files is there" check no.json --missing ignore)
run(2 - "takes error, warn or ignore" check a.json --missing maybe)
if(EMIT)
  run(2 - "cannot read no.json" combine a.json no.json b.json --to json)
  run(0 "\"b\"" "no.json is not there" combine no.json a.json b.json --to json --missing warn)
  run(0 "\"a\"" "embedded" combine a.json no.json --to json --missing ignore)
  run(2 - "none of the files is there" combine no.json nor.json --to json --missing ignore)
endif()
