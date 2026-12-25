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
  set(o "${o}" PARENT_SCOPE)
endfunction()

# made(<name> <document> <expected-exit> <text on stderr> <arg>...): a
# document of its own, under a contract that is open.
file(WRITE "${WORK}/open.json" "{\"type\": \"object\"}")
function(made name text expected needle)
  file(WRITE "${WORK}/${name}.src.json" "${text}")
  run(${name} ${expected} "${needle}" --schema open.json --unknown warn
      --source ${name}.src.json=user-file ${ARGN})
  set(o "${o}" PARENT_SCOPE)
endfunction()

set(c --target c --out x.h)
set(b --target c-baked --out x.c)
made(wide "{\"a\": 2147483648}" 2 "'a': it needs 64 bits: pass --int64" ${c})
made(wide64 "{\"a\": 2147483648, \"b\": -9223372036854775808}" 0 "" ${c}
     --int64)
made(clash "{\"a-b\": 1, \"a_b\": 2}" 2 "another key makes the same C name"
     ${c})
made(clash_count "{\"l\": [1], \"l_count\": 2}" 2 "the same C name" ${c})
made(tables "{\"s\": [{\"p\": 1}]}" 0 "" ${c})
file(READ "${WORK}/x.h" text)
set(like "    struct {\n        app_int p; [^\n]*\n    } s\\[1\\];\n")
if(NOT text MATCHES "${like}    unsigned s_count;\n")
  message(FATAL_ERROR "tables: the declaration\n${text}")
endif()
file(READ "${WORK}/x.c" text)
set(like "    {\n        /\\* user-file, [^\n]* \\*/\n        {\n            1L,\n")
if(NOT text MATCHES "${like}        },\n    }, 1u,\n")
  message(FATAL_ERROR "tables: the definition\n${text}")
endif()
# One struct for all of them: the same members, types and lengths.
set(differ "the tables of this array differ here")
made(less "{\"s\": [{\"p\": 1, \"q\": 2}, {\"q\": 1}]}" 2 "'s.0.p': ${differ}" ${c})
made(more "{\"s\": [{\"q\": 1}, {\"p\": 1, \"q\": 2}]}" 2 "'s.1.p': ${differ}" ${c})
made(last "{\"s\": [{\"q\": 1}, {\"q\": 2, \"r\": 2}]}" 2 "'s.1.r': ${differ}" ${c})
made(types "{\"s\": [{\"p\": 1}, {\"p\": \"x\"}]}" 2 "'s.1.p': ${differ}" ${c})
made(lengths "{\"s\": [{\"p\": [1]}, {\"p\": [1, 2]}]}" 2 "'s.1.p.1': ${differ}" ${c})
made(
  deep "{\"s\": [{\"t\": [{\"a\": 1}]}, {\"t\": [{\"a\": 1}, {\"a\": 2}]}]}" 2
  "'s.1.t.1.a': ${differ}" ${c})
made(inner_null "{\"s\": [{\"p\": [1]}, {\"p\": [1, null]}]}" 2
     "'s.1.p.count': ${differ}" ${c})
# The key space has s.10 before s.2.
set(eleven "{\"p\": 0}")
foreach(i RANGE 1 9)
  set(eleven "${eleven}, {\"p\": ${i}}")
endforeach()
made(eleven "{\"s\": [${eleven}, {\"p\": 10}]}" 0 "" ${c})
file(READ "${WORK}/x.c" text)
string(REGEX MATCHALL "[0-9]+L," text "${text}")
if(NOT text STREQUAL "0L,;1L,;2L,;3L,;4L,;5L,;6L,;7L,;8L,;9L,;10L,")
  message(FATAL_ERROR "eleven: the order is ${text}")
endif()
made(eleventh "{\"s\": [${eleven}, {\"p\": true}]}" 2 "'s.10.p': ${differ}" ${c})
set(form "has no plain C form; --target c-baked writes it")
foreach(
  no
  "{\"p\": 1}, null"
  "null, {\"p\": 1}"
  "{\"p\": 1}, 1"
  "1, {\"p\": 1}"
  "[1], [2]"
  "[{\"p\": 1}]"
  "{}, {}"
  "{\"p\": 1}, {}")
  made(no_form "{\"s\": [${no}]}" 2 "${form}" ${c})
endforeach()
made(clash_in "{\"s\": [{\"a-b\": 1, \"a_b\": 2}]}" 2 "the same C name" ${c})
made(clash_tables "{\"s\": [{\"a\": 1}], \"s_count\": 2}" 2 "the same C name" ${c})
made(wide_in "{\"s\": [{\"a\": 1}, {\"a\": 2147483648}]}" 2
     "'s.1.a': it needs 64 bits" ${c})
made(tables_baked "{\"s\": [{\"p\": 1}]}" 0 "" ${b})
made(with_null "{\"s\": [42, null]}" 2 "or with a null" ${c})
made(only_null "{\"s\": [null]}" 2 "or with a null" ${c})
# An empty one has no element to say what its values are.
file(
  WRITE "${WORK}/tables.json"
  "{\"type\": \"object\", \"properties\": {\"s\": {\"type\": \"array\", \"items\": \
{\"type\": \"object\", \"properties\": {\"p\": {\"type\": \"integer\"}}}}}}")
file(WRITE "${WORK}/empty.json" "{\"s\": []}")
if(MEMBERS)
  set(none "'s.count': an empty array of tables has no plain C form")
  run(no_tables 2 "${none}" --schema tables.json --source empty.json=user-file
      ${c})
  file(WRITE "${WORK}/nothing.json" "{}")
  # One that no source has is not there, as any key.
  run(no_source 2 "there is nothing to write" --schema tables.json --source
      nothing.json=user-file --include defaults ${c})
  # A default makes the members of all the tables the same.
  file(
    WRITE "${WORK}/dflt.json"
    "{\"type\": \"object\", \"properties\": {\"s\": {\"type\": \"array\", \"items\": \
{\"type\": \"object\", \"properties\": {\"p\": {\"type\": \"integer\", \"default\": 7}, \
\"q\": {\"type\": \"integer\"}}}}}}")
  file(WRITE "${WORK}/two.json" "{\"s\": [{\"p\": 1, \"q\": 1}, {\"q\": 2}]}")
  run(dflt 2 "'s.0.p': ${differ}, and a C array has one struct; --include defaults"
      --schema dflt.json --source two.json=user-file ${c})
  run(dflt_all 0 "" --schema dflt.json --source two.json=user-file --include defaults
      ${c})
endif()
# A table with a `count` and an index is a table until the two agree.
made(not_a_list "{\"s\": {\"count\": 9, \"0\": 42}}" 0 "" ${c})
file(READ "${WORK}/x.c" text)
string(FIND "${text}" "        42L,\n        9L,\n" at)
if(at EQUAL -1)
  message(FATAL_ERROR "not_a_list: a member is lost\n${text}")
endif()
# The manifest has both files, each under its own digest.
made(manifest "{\"a\": 1}" 0 "" ${c} --manifest m.json)
file(READ "${WORK}/m.json" text)
file(SHA256 "${WORK}/x.h" sum_header)
file(SHA256 "${WORK}/x.c" sum_source)
string(FIND "${text}" "\"path\": \"x.h\", \"sha256\": \"${sum_header}\", \
\"source\": {\"path\": \"x.c\", \"sha256\": \"${sum_source}\"}}" at)
if(at EQUAL -1)
  message(FATAL_ERROR "manifest: not the files' digests\n${text}")
endif()
# With --json the list says why there is no output.
made(listed "{\"a\": 2147483648}" 2 "" ${c} --json)
if(NOT o MATCHES "\"valid\": false" OR NOT o MATCHES "it needs 64 bits")
  message(FATAL_ERROR "listed: the error is not in the list\n${o}")
endif()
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
# A header's name goes into the #include as it is.
made(wide_header "{\"a\": 1}" 0 "" --target c --out "ayar-ü.h")
file(READ "${WORK}/ayar-ü.c" text)
string(FIND "${text}" "#include \"ayar-ü.h\"\n" at)
if(at EQUAL -1)
  message(FATAL_ERROR "wide_header: not the header's name\n${text}")
endif()
# No file on Windows has a quote in its name.
if(NOT CMAKE_HOST_WIN32)
  made(quoted_header "{\"a\": 1}" 2 "cannot be named in an #include"
       --target c --out "a\"b.h")
endif()
made(empty "{}" 2 "there is nothing to write" ${c})
made(pair "{\"a\": 1}" 2 "would be written over" ${c} --manifest x.c)
