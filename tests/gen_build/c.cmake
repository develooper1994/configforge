# `gen build --target c` and `--target c-baked` (Y-27, D-208): the programs
# made of the two outputs say what the library says of the same file, and
# what has no form in C is refused by name.
cmake_minimum_required(VERSION 3.10)
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
set(DIR "${CMAKE_CURRENT_LIST_DIR}")

function(says var)
  execute_process(
    COMMAND ${ARGN}
    WORKING_DIRECTORY "${DIR}"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE o
    ERROR_VARIABLE e)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "${ARGN}: exit ${rc}\n${o}${e}")
  endif()
  set(${var} "${o}" PARENT_SCOPE)
endfunction()

says(want "${LIBRARY}" c.toml)
says(plain "${PLAIN}")
says(baked "${BAKED}")
says(want_explain "${LIBRARY}" c.toml explain)
says(baked_explain "${BAKED}" explain)
foreach(which plain baked)
  if(NOT want STREQUAL "${${which}}")
    message(FATAL_ERROR "${which}:\n${${which}}\nthe library:\n${want}")
  endif()
endforeach()
if(NOT want_explain STREQUAL baked_explain)
  message(
    FATAL_ERROR "explain:\n${baked_explain}\nthe library:\n${want_explain}")
endif()

# A misspelt key does not compile, and the same file without it does.
if(CC)
  foreach(misspelt "" "-DMISSPELT=1")
    execute_process(
      COMMAND "${CC}" -std=c89 -fsyntax-only -DFROM_PLAIN=1 ${misspelt}
              "-I${PLAIN_DIR}" "${DIR}/c_values.c"
      RESULT_VARIABLE rc
      ERROR_VARIABLE e)
    if((misspelt AND rc EQUAL 0) OR (NOT misspelt AND NOT rc EQUAL 0))
      message(FATAL_ERROR "compiling with '${misspelt}': exit ${rc}\n${e}")
    endif()
  endforeach()
endif()

# No parser, and in plain C nothing of ConfigForge at all.
if(NM)
  foreach(which PLAIN BAKED)
    execute_process(
      COMMAND "${NM}" "${${which}}"
      RESULT_VARIABLE rc
      OUTPUT_VARIABLE symbols
      ERROR_QUIET)
    string(REGEX MATCHALL "[^\n]* _?cfi?_[a-z0-9_]+" ours "${symbols}")
    if(which STREQUAL "BAKED")
      list(FILTER ours EXCLUDE REGEX " _?cf_baked_")
    endif()
    if(ours)
      message(FATAL_ERROR "${which} holds more of the library: ${ours}")
    endif()
  endforeach()
endif()

# run(<name> <expected-exit> <text on stderr> <arg>...)
function(run name expected needle)
  execute_process(
    COMMAND "${GEN}" build ${ARGN}
    WORKING_DIRECTORY "${WORK}"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE o
    ERROR_VARIABLE e)
  string(FIND "${e}" "${needle}" at)
  if(NOT "${rc}" STREQUAL "${expected}" OR at EQUAL -1)
    message(FATAL_ERROR "${name}: exit ${rc}, not ${expected}\n${o}${e}")
  endif()
endfunction()

# made(<name> <document> <expected-exit> <text on stderr> <arg>...): a
# document of its own, under a contract that is open.
file(WRITE "${WORK}/open.json" "{\"type\": \"object\"}")
function(made name text expected needle)
  file(WRITE "${WORK}/${name}.src.json" "${text}")
  run(${name} ${expected} "${needle}" --schema open.json --unknown warn
      --source ${name}.src.json=user-file ${ARGN})
endfunction()

set(c --target c --out x.h)
set(b --target c-baked --out x.c)
made(wide "{\"a\": 2147483648}" 2 "'a': it needs 64 bits: pass --int64" ${c})
made(wide64 "{\"a\": 2147483648, \"b\": -9223372036854775808}" 0 "" ${c}
     --int64)
made(clash "{\"a-b\": 1, \"a_b\": 2}" 2 "another key makes the same C name"
     ${c})
made(clash_count "{\"l\": [1], \"l_count\": 2}" 2 "the same C name" ${c})
made(tables "{\"s\": [{\"p\": 1}]}" 2 "an array of tables" ${c})
made(tables_baked "{\"s\": [{\"p\": 1}]}" 0 "" ${b})
made(mixed "{\"s\": [1, \"x\"]}" 2 "more than one type" ${c})
made(mixed_baked "{\"s\": [1, \"x\"]}" 0 "" ${b})
made(many "{\"l\": [0,1,2,3,4,5,6,7,8,9,10,11]}" 0 "" ${c})
file(READ "${WORK}/x.c" text)
string(FIND "${text}"
            "{0L, 1L, 2L, 3L, 4L, 5L, 6L, 7L, 8L, 9L, 10L, 11L}, 12u" at)
if(at EQUAL -1)
  message(FATAL_ERROR "many: the elements are not in their order\n${text}")
endif()
made(symbol "{\"a\": 1}" 0 "" ${c} --symbol my_app)
file(READ "${WORK}/x.h" text)
string(FIND "${text}" "extern const struct my_app_config MY_APP_CONFIG;" at)
if(at EQUAL -1)
  message(FATAL_ERROR "symbol:\n${text}")
endif()
foreach(bad 1a class a-b _x)
  made(bad_symbol "{\"a\": 1}" 2 "cannot name something in C" ${c} --symbol
       "${bad}")
endforeach()
made(not_c "{\"a\": 1}" 2 "is for the target" --target json --symbol x)
made(not_c64 "{\"a\": 1}" 2 "--int64 is for the target c" ${b} --int64)
made(no_header "{\"a\": 1}" 2 "is two files" --target c)
made(empty "{}" 2 "there is nothing to write" ${c})
made(pair "{\"a\": 1}" 2 "would be written over" ${c} --manifest x.c)
