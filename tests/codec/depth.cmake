# `--max-depth <n>` (D-330, D-331): a document of more levels is refused with its
# place, by every command that reads one, and a number past the build's is read that
# deep, up to the ceiling.
#
#   -DCODEC=<the program>  -DWORK=<a directory of its own>
#   -DJSON=ON|OFF  -DFIXED=ON|OFF  -DYAML_OTHER=ON|OFF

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
  set(at 0)
  if(NOT text STREQUAL "") # "" in "" is found by some versions of CMake only
    string(FIND "${out}" "${text}" at)
  endif()
  if(NOT rc EQUAL want OR at LESS 0)
    message(FATAL_ERROR "codec ${ARGN}\nexit ${rc}, not ${want}, or without '${text}':\n${out}")
  endif()
endfunction()

run(0 "deep.json: ok" check deep.json --max-depth 3)
run(1 "deep.json:1:13: the document nests deeper than 2 levels" check deep.json --max-depth 2)
run(1 "reason: depth" check deep.json --max-depth 2)
# A build without threads takes one job.
execute_process(COMMAND "${CODEC}" check --jobs 2 none ERROR_VARIABLE jobs_err OUTPUT_QUIET)
if(NOT jobs_err MATCHES "this build has no threads")
  run(1 "deeper than 2 levels" check --jobs 2 deep.json deep.json --max-depth 2)
endif()
run(0 "a.b.c" dump deep.json --max-depth 3)
run(1 "deeper than 2 levels" dump deep.json --max-depth 2)
if(EMIT)
  run(0 "\"c\": 1" format deep.json --max-depth 3)
  run(1 "deeper than 1 levels" format deep.json --max-depth 1)
  run(1 "the output:3:10: the document nests deeper than 2 levels" format deep.json --max-write-depth 2)
  run(0 "\"c\": 1" format deep.json --max-write-depth 3 --max-depth 4)
endif()
run(2 "--max-depth takes 1 to" check deep.json --max-depth 99999)
run(2 "--max-depth takes" check deep.json --max-depth 0)
run(2 "" check deep.json --max-depth)

# Past the build's levels, unless the build fixes its limits.
if(NOT FIXED)
  foreach(levels 100 1024)
    math(EXPR inside "${levels} - 1")
    string(REPEAT "{\"a\":" ${inside} opened)
    string(REPEAT "}" ${levels} closed)
    file(WRITE ${WORK}/${levels}.json "${opened}{\"b\":1${closed}\n")
    run(0 ": ok" check ${levels}.json --max-depth ${levels})
    run(1 "deeper than ${inside} levels" check ${levels}.json --max-depth ${inside})
    run(1 "reason: depth" check ${levels}.json)
    run(0 "a.a.a" dump ${levels}.json --max-depth ${levels})
    run(0 "a.a.a" textconv ${levels}.json --max-depth ${levels})
    if(EMIT)
      run(0 "\"b\": 1" format ${levels}.json --max-depth ${levels})
      run(1 "deeper than ${inside} levels" format ${levels}.json --max-write-depth
          ${inside} --max-depth ${levels})
      set(targets)
      foreach(format YAML TOML CBOR MSGPACK BSON UBJSON SMILE)
        # TOML's table paths stop at CF_KEY_MAX bytes, which 1024 levels pass.
        # YAML through libyaml or libfyaml keeps the build's levels (docs/Limits.md).
        if(${format} AND NOT (format MATCHES "^TOML$" AND levels EQUAL 1024)
           AND NOT (format MATCHES "^YAML$" AND YAML_OTHER))
          string(TOLOWER ${format} name)
          list(APPEND targets ${name})
        endif()
      endforeach()
      foreach(name ${targets})
        run(0 "" convert ${levels}.json --to ${name} --out ${levels}.${name} --max-depth ${levels})
        run(0 "\"b\": " convert ${levels}.${name} --to json --max-depth ${levels})
      endforeach()
    endif()
  endforeach()
endif()
file(REMOVE_RECURSE ${WORK})
