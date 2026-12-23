# examples/c/documents.c beside the commands it stands for (L-32): the same
# bytes, or the same answer where the command says it in words of its own.
#
#   cmake -DDOCUMENTS=<program> -DCODEC=<configforge-codec>
#         -DDIFF=<configforge-diff> -DDIR=<scratch directory>
#         -P documents_test.cmake
cmake_minimum_required(VERSION 3.10)

file(REMOVE_RECURSE "${DIR}")
file(MAKE_DIRECTORY "${DIR}")
# Values, then arrays, then tables: the order the command puts them in, and
# the library leaves as it is.
file(WRITE "${DIR}/a.json"
     "{\"d\": \"x y\", \"e\": 1.5, \"f\": true, \"a\": {\"b\": 1, \"c\": [1, 2]}}\n")
file(WRITE "${DIR}/b.toml" "d = \"z\"\ne = 1.5\nf = true\n[a]\ng = 3\nc = [1, 2]\n")
file(WRITE "${DIR}/same.toml"
     "f = true\ne = 1.5\nd = \"x y\"\n[a]\nc = [1, 2]\nb = 1\n")
file(WRITE "${DIR}/plain" "{\"a\": 1}\n")
file(WRITE "${DIR}/bad.json" "{\n\"a\" 1}\n")
string(ASCII 101 233 10 latin1)
file(WRITE "${DIR}/latin1.txt" "${latin1}")

# run(<prefix> <program> <argument>...): <prefix>_rc, _out and _err.
function(run prefix)
  execute_process(
    COMMAND ${ARGN}
    WORKING_DIRECTORY "${DIR}"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
  string(REPLACE "\r" "" out "${out}")
  set(${prefix}_rc
      "${rc}"
      PARENT_SCOPE)
  set(${prefix}_out
      "${out}"
      PARENT_SCOPE)
  set(${prefix}_err
      "${err}"
      PARENT_SCOPE)
endfunction()

# The bytes and the exit code of the two are one.
macro(same what)
  if(NOT ours_rc EQUAL theirs_rc OR NOT ours_out STREQUAL theirs_out)
    message(FATAL_ERROR "${what}: the example says (${ours_rc})\n${ours_out}"
                        "and the command (${theirs_rc})\n${theirs_out}")
  endif()
endmacro()

macro(want what)
  if(NOT (${ARGN}))
    message(FATAL_ERROR "${what}\n${ours_rc}: ${ours_out}${ours_err}"
                        "${theirs_rc}: ${theirs_out}${theirs_err}")
  endif()
endmacro()

run(ours "${DOCUMENTS}" dump a.json)
run(theirs "${CODEC}" textconv a.json)
same("dump")
want("dump: an answer" ours_rc EQUAL 0)

run(ours "${DOCUMENTS}" format b.toml)
run(theirs "${CODEC}" format b.toml)
same("format")
want("format: an answer" ours_rc EQUAL 0)

foreach(to json yaml toml)
  run(ours "${DOCUMENTS}" convert a.json ${to})
  run(theirs "${CODEC}" convert a.json --to ${to})
  same("convert to ${to}")
  want("convert: an answer" ours_rc EQUAL 0)
endforeach()

run(ours "${DOCUMENTS}" recode latin1.txt latin1)
run(theirs "${CODEC}" recode latin1.txt --from latin1)
same("recode")
want("recode: an answer" ours_rc EQUAL 0)

foreach(file a.json plain bad.json)
  run(ours "${DOCUMENTS}" check ${file})
  run(theirs "${CODEC}" check ${file})
  want("check ${file}" ours_rc EQUAL theirs_rc)
endforeach()
want("check: the reader's place" ours_err MATCHES "bad.json:2:")
want("check: the command's too" "${theirs_out}${theirs_err}" MATCHES
     "bad.json:2:")

run(ours "${DOCUMENTS}" encoding latin1.txt)
run(theirs "${CODEC}" recode latin1.txt --check)
want("recode --check" ours_rc EQUAL 1 AND theirs_rc EQUAL 1)

run(ours "${DOCUMENTS}" detect plain)
run(theirs "${CODEC}" detect plain)
want("detect" ours_out STREQUAL "json\n" AND theirs_out MATCHES "json")

run(ours "${DOCUMENTS}" list)
run(theirs "${CODEC}" list)
string(REGEX MATCHALL "[^\n]+\n" lines "${ours_out}")
string(REGEX MATCHALL "[^\n]+\n" rows "${theirs_out}")
list(LENGTH lines n)
list(LENGTH rows m)
want("list: as many formats" n EQUAL m AND n GREATER 0)

run(ours "${DOCUMENTS}" holds toml)
run(theirs "${CODEC}" pairs)
want("pairs: TOML has no null" ours_out MATCHES "null: no" AND theirs_out
                                                                MATCHES
                                                                "json\ttoml\tnull")

run(ours "${DOCUMENTS}" diff a.json b.toml)
run(theirs "${DIFF}" a.json b.toml)
want("diff: different" ours_rc EQUAL 1 AND theirs_rc EQUAL 1)
want("diff: the same keys"
     ours_out STREQUAL "removed\ta.b\nadded\ta.g\nchanged\td\n" AND theirs_out
     MATCHES "removed.*b.*added.*g.*changed.*d")
run(ours "${DOCUMENTS}" diff a.json same.toml)
run(theirs "${DIFF}" a.json same.toml)
same("diff: nothing")
want("diff: equal" ours_rc EQUAL 0)
