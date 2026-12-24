# `configforge combine` (C-41): documents merged by their typed values.
#
#   -DCODEC=<the program>  -DWORK=<a directory of its own>
#   -DJSON, -DTOML, -DYAML, -DINI, -DCBOR, -DCOMPRESS=ON|OFF

cmake_minimum_required(VERSION 3.10)

if(NOT JSON OR NOT TOML OR NOT YAML)
  message(STATUS "skipped: needs JSON, TOML and YAML")
  return()
endif()

file(REMOVE_RECURSE ${WORK})
file(MAKE_DIRECTORY ${WORK})

# ed(<expected-exit> <stdout or -> <stderr regex or -> <args>...)
function(ed expect_rc expect_out err_re)
  execute_process(
    COMMAND ${CODEC} ${ARGN}
    WORKING_DIRECTORY ${WORK}
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
  set(shown "codec ${ARGN}\nexit ${rc}\nstdout:\n${out}\nstderr:\n${err}")
  if(NOT rc EQUAL expect_rc)
    message(FATAL_ERROR "expected exit ${expect_rc}\n${shown}")
  endif()
  if(NOT expect_out STREQUAL "-" AND NOT out STREQUAL expect_out)
    message(FATAL_ERROR "expected on stdout:\n${expect_out}\n${shown}")
  endif()
  if(NOT err_re STREQUAL "-" AND NOT err MATCHES "${err_re}")
    message(FATAL_ERROR "stderr does not match '${err_re}'\n${shown}")
  endif()
  # What a document holds is in no message.
  if(err MATCHES "hunter2" OR (NOT expect_out STREQUAL "-" AND NOT expect_out
                                                              MATCHES "hunter2"
                               AND out MATCHES "hunter2"))
    message(FATAL_ERROR "a value is shown\n${shown}")
  endif()
endfunction()

# is(<file> <text>): the file is that text.
function(is name text)
  file(READ ${WORK}/${name} got)
  if(NOT got STREQUAL text)
    message(FATAL_ERROR "${name} is\n${got}\nand not\n${text}")
  endif()
endfunction()

# none(<file>...): none of them is there.
function(none)
  foreach(name ${ARGN})
    if(EXISTS ${WORK}/${name})
      message(FATAL_ERROR "${name} was written")
    endif()
  endforeach()
endfunction()

file(WRITE ${WORK}/a.json
     "{\"server\": {\"port\": 80, \"host\": \"a\"}, \"list\": [1, 2], \"x\": 1}")
file(WRITE ${WORK}/b.toml "x = 1\nlist = [1, 2]\n[server]\nname = 'n'\nport = 81\n")
file(WRITE ${WORK}/c.yaml "server:\n  host: a\n  tls: yes\n")

# A conflict names its path and both places, and leaves the destination.
file(WRITE ${WORK}/keep.json "kept")
ed(1 "" "/server/port: a.json:1 an integer, b.toml:5 an integer\n" combine a.json
   b.toml --out keep.json --overwrite)
is(keep.json "kept")
ed(1 "" "1 conflict\\(s\\) *; *nothing written" combine a.json b.toml --out no.json
   --on-conflict error)
none(no.json)

# Each policy, the names in the order they first come, and equal values and
# arrays one.
set(tail "    \"host\": \"a\",\n    \"name\": \"n\"\n  }\n}\n")
set(top "{\n  \"x\": 1,\n  \"list\": [\n    1,\n    2\n  ],\n  \"server\": {\n")
ed(0 "${top}    \"port\": 80,\n${tail}" "the first is taken" combine a.json b.toml --to
   json --on-conflict first)
ed(0 "${top}    \"port\": 81,\n${tail}" "the last is taken" combine a.json b.toml --to
   json --on-conflict last)

# Three formats into a fourth spelling of one, N=0 said.
ed(0 "" "embedded depth: N=0 \\(outer document only\\)" combine a.json c.yaml --out
   m.toml)
is(m.toml "x = 1\nlist = [1, 2]\n\n[server]\nport = 80\nhost = \"a\"\ntls = \"yes\"\n")

# Types: 1 and "1", 1 and 1.0, a table and a value, an array in another order.
file(WRITE ${WORK}/t1.json "{\"v\": 1, \"o\": {\"a\": [1, 2]}}")
foreach(other "\"v\": \"1\"" "\"v\": 1.0" "\"v\": null" "\"v\": true" "\"o\": 3"
              "\"o\": {\"a\": [2, 1]}" "\"o\": {\"a\": [1]}"
              "\"o\": {\"a\": [1, 2, 3]}" "\"v\": {}")
  file(WRITE ${WORK}/t2.json "{${other}}")
  ed(1 "" "1 conflict" combine t1.json t2.json --to json)
endforeach()
file(WRITE ${WORK}/t2.json "{\"o\": {\"a\": [1, 2]}, \"v\": 1}")
ed(0 "-" "^[^/]*$" combine t1.json t2.json --to json)

# Objects inside an array are equal whatever the order of their names, and an
# empty table adds itself.
file(WRITE ${WORK}/o1.json "{\"l\": [{\"a\": 1, \"b\": {}}], \"e\": {}}")
file(WRITE ${WORK}/o2.json "{\"l\": [{\"b\": {}, \"a\": 1}], \"f\": {}}")
ed(0 "" "-" combine o1.json o2.json --out o3.json)
ed(0 "{\"l\":[{\"a\":1,\"b\":{}}],\"e\":{},\"f\":{}}" "-" format o3.json --compact)

# The last of three, twice replaced, stays where the first was.
file(WRITE ${WORK}/l1.json "{\"a\": 1, \"b\": 1, \"c\": 1}")
file(WRITE ${WORK}/l2.json "{\"b\": {\"k\": 2}}")
file(WRITE ${WORK}/l3.json "{\"c\": 3, \"b\": [3], \"d\": 4}")
ed(0 "{\n  \"a\": 1,\n  \"c\": 3,\n  \"d\": 4,\n  \"b\": [\n    3\n  ]\n}\n"
   "/b: l1.json:1 an integer, l2.json a table; the last.*/b: l2.json a table, l3.json an array"
   combine l1.json l2.json l3.json --to json --on-conflict last)
ed(0 "a: 1\nb: 1\nc: 1\nd: 4\n" "-" combine l1.json l2.json l3.json --to yaml
   --on-conflict first)

# No value in a message, no name that a terminal would obey, and the pointer's
# own two bytes escaped.
file(WRITE ${WORK}/s1.json "{\"pass\": \"hunter2\", \"a/b~c\": 1, \"e\\u001b\": 1}")
file(WRITE ${WORK}/s2.json "{\"pass\": \"hunter2x\", \"a/b~c\": 2, \"e\\u001b\": 2}")
# U+009B, which begins a terminal's command, is shown and not sent.
string(ASCII 194 155 csi)
file(WRITE ${WORK}/c1.json "{\"${csi}31m\": 1}")
file(WRITE ${WORK}/c2.json "{\"${csi}31m\": 2}")
ed(1 "" "/.xc2.x9b31m: " combine c1.json c2.json --to json)

ed(1 "" "/pass: s1.json:1 a text, s2.json:1 a text\n/a~1b~0c: .*/e.x1b: " combine
   s1.json s2.json --to json)

# What the output's format cannot hold: nothing written, and it is named.
file(WRITE ${WORK}/n.json "{\"gone\": null}")
ed(1 "" "gone: a null, which toml cannot hold.*nothing written" combine a.json n.json
   --out n.toml)
none(n.toml)

# A destination that is there, an extension no format has, and none at all.
ed(2 "" "m.toml is there; --overwrite" combine a.json c.yaml --out m.toml)
ed(2 "" "no format has this extension" combine a.json c.yaml --out m.nosuch)
ed(2 "" "name the output's format with --to" combine a.json c.yaml)
ed(2 "" "no format called 'nosuch'" combine a.json c.yaml --to nosuch)
ed(2 "" "cannot read gone.json" combine a.json gone.json --to json)
file(WRITE ${WORK}/bad.json "{\"a\": ")
ed(1 "" "bad.json:1" combine a.json bad.json --to json --out bad.out)
none(bad.out m.nosuch)

# --dry-run writes nothing and says what would be.
ed(0
   "/server/port: a.json:1 an integer, b.toml:5 an integer; the last is taken\n2 documents, 1 conflict(s), as yaml to d.yaml; nothing written\n"
   "-" combine a.json b.toml --out d.yaml --on-conflict last --dry-run)
none(d.yaml)

# Onto an input, read whole before.
file(WRITE ${WORK}/own.json "{\"a\": 1}")
ed(0 "" "-" combine own.json n.json --out own.json --overwrite)
is(own.json "{\n  \"a\": 1,\n  \"gone\": null\n}\n")

# Eight documents that all have the same 40 names and 20 of their own: a member that
# was replaced does not come back when the table of members grows.
set(names "")
set(own "")
set(inputs "")
foreach(d RANGE 1 8)
  set(text "{\"t\": {")
  foreach(k RANGE 1 40)
    string(APPEND text "\"k${k}\": ${d}, ")
  endforeach()
  foreach(k RANGE 1 20)
    string(APPEND own ",\n    \"d${d}k${k}\": ${k}")
    string(APPEND text "\"d${d}k${k}\": ${k}")
    if(k LESS 20)
      string(APPEND text ", ")
    endif()
  endforeach()
  file(WRITE ${WORK}/many${d}.json "${text}}}")
  list(APPEND inputs many${d}.json)
endforeach()
foreach(k RANGE 1 40)
  string(APPEND names ",\n    \"k${k}\": 8")
endforeach()
string(SUBSTRING "${names}" 1 -1 names)
ed(0 "" "-" combine ${inputs} --out many.json --on-conflict last)
is(many.json "{\n  \"t\": {${names}${own}\n  }\n}\n")

if(INI)
  # A text of a format with no types is its characters; the same as TOML's.
  file(WRITE ${WORK}/i.ini "[server]\nname = n\n")
  ed(0 "-" "ini carries no types" combine b.toml i.ini --to toml)
endif()
if(COMPRESS AND CBOR)
  ed(0 "" "-" combine a.json c.yaml --out z.cbor.gz)
  ed(0 "80\n" "-" get z.cbor.gz server.port)
endif()

ed(2 "" "codec: combine <file> <file>" combine a.json --to json)
ed(2 "" "codec: combine <file> <file>" combine a.json c.yaml --on-conflict never)
ed(2 "" "codec: combine <file> <file>" combine a.json c.yaml --to json --to toml)
ed(2 "" "codec: combine <file> <file>" combine a.json c.yaml --out)
ed(2 "" "codec: combine <file> <file>" combine a.json c.yaml --nosuch)
