# `configforge codec convert` and `configforge codec format`: a document
# written in another format, and what the target could not hold. It writes
# its own inputs.
#
#   -DCODEC=<the program>  -DWORK=<a directory of its own>  -DCBOR=ON|OFF
#   -DMSGPACK=ON|OFF  -DBSON=ON|OFF  -DUBJSON=ON|OFF  -DSMILE=ON|OFF
#   -DCSV=ON|OFF
#   -DJSONL=ON|OFF

cmake_minimum_required(VERSION 3.10)

file(REMOVE_RECURSE ${WORK})
file(MAKE_DIRECTORY ${WORK})

# cv_case(<name> <expected-exit> <stderr regex or -> <args>...): runs the
# program on `codec <args>`, checks the exit code and stderr, and leaves
# the output in cv_out and cv_err.
function(cv_case name expect_rc err_re)
  execute_process(
    COMMAND ${CODEC} ${ARGN}
    WORKING_DIRECTORY ${WORK}
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
  set(shown
      "${name}: codec ${ARGN}\nexit ${rc}\nstdout:\n${out}\nstderr:\n${err}")
  if(NOT rc EQUAL expect_rc)
    message(FATAL_ERROR "expected exit ${expect_rc}\n${shown}")
  endif()
  if(NOT err_re STREQUAL "-" AND NOT err MATCHES "${err_re}")
    message(FATAL_ERROR "stderr does not match '${err_re}'\n${shown}")
  endif()
  set(cv_out
      "${out}"
      PARENT_SCOPE)
  set(cv_err
      "${err}"
      PARENT_SCOPE)
endfunction()

# cv_has(<text> <needle>) and cv_lacks: plain substring checks.
function(cv_has text needle)
  string(FIND "${text}" "${needle}" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "'${needle}' is not in:\n${text}")
  endif()
endfunction()

function(cv_lacks text needle)
  string(FIND "${text}" "${needle}" at)
  if(NOT at EQUAL -1)
    message(FATAL_ERROR "'${needle}' is in:\n${text}")
  endif()
endfunction()

# cv_times(<text> <needle> <n>): the needle is there exactly n times.
function(cv_times text needle n)
  string(REPLACE "${needle}" "#" cut "${text}")
  string(REGEX MATCHALL "#" hits "${cut}")
  list(LENGTH hits k)
  if(NOT k EQUAL n)
    message(
      FATAL_ERROR "'${needle}' is in the text ${k} times, not ${n}:\n${text}")
  endif()
endfunction()

# JSON to TOML and back.
file(
  WRITE ${WORK}/a.json
  "{\"server\": {\"port\": 8080, \"host\": \"web\"}, \"tags\": [\"a\", \"b\"]}")
cv_case(
  json_toml
  0
  "^$"
  convert
  a.json
  --to
  toml
  --out
  a.toml)
file(READ ${WORK}/a.toml toml)
cv_has("${toml}" "port = 8080")
cv_has("${toml}" "host = \"web\"")
cv_case(
  json_toml_back
  0
  "note: toml can hold comments"
  convert
  a.toml
  --to
  json)
cv_has("${cv_out}" "\"port\": 8080")

# A table's values come first, then its tables.
file(WRITE ${WORK}/o.json "{\"s\": {\"k\": 1}, \"r\": 2}")
cv_case(
  order
  0
  -
  convert
  o.json
  --to
  ini)
string(FIND "${cv_out}" "r = 2" at_r)
string(FIND "${cv_out}" "[s]" at_s)
if(at_r EQUAL -1
   OR at_s EQUAL -1
   OR at_r GREATER at_s)
  message(FATAL_ERROR "order: 'r = 2' must come before '[s]':\n${cv_out}")
endif()

# TOML has no null: a finding, and under --strict nothing is written.
file(WRITE ${WORK}/n.json "{\"a\": null, \"b\": 1}")
cv_case(
  null_toml
  0
  "a: a null, which toml cannot hold; left out"
  convert
  n.json
  --to
  toml
  --out
  n.toml)
file(READ ${WORK}/n.toml ntoml)
cv_has("${ntoml}" "b = 1")
cv_lacks("${ntoml}" "a")
cv_case(
  null_strict
  1
  "a: a null, which toml cannot hold; left out"
  convert
  n.json
  --to
  toml
  --strict
  --out
  s.toml)
cv_has("${cv_err}" "nothing written")
if(EXISTS ${WORK}/s.toml)
  message(FATAL_ERROR "null_strict: s.toml was written")
endif()

# Dropping the only leaf of a named table leaves the array slot in place.
file(WRITE ${WORK}/inline.json
     "{\"a\": [{\"nested\": {\"inner\": {\"omitted\": null}}}, {\"keep\": 1}]}")
cv_case(
  inline_empty_toml
  0
  "a\\.0\\.nested\\.inner\\.omitted: a null, which toml cannot hold"
  convert
  inline.json
  --to
  toml)
cv_has("${cv_out}" "a = [{  }, { keep = 1 }]")
cv_lacks("${cv_err}" "an empty table")

# What INI cannot hold: an array of tables, an empty array, a line break.
file(WRITE ${WORK}/t.json
     "{\"k\": \"v\", \"n\": 5, \"s\": {\"list\": [{\"x\": 1}]}}")
cv_case(
  tables_ini
  0
  "s.list: an array of tables, which ini cannot hold; left out"
  convert
  t.json
  --to
  ini)
cv_has("${cv_err}" "ini carries no types: 1 value(s)")
cv_has("${cv_out}" "k = v")
file(WRITE ${WORK}/e.json "{\"e\": [], \"k\": \"v\"}")
cv_case(
  empty_ini
  0
  "e: an empty array"
  convert
  e.json
  --to
  ini)
file(WRITE ${WORK}/m.json "{\"m\": \"a\\nb\", \"k\": \"v\"}")
cv_case(
  lines_ini
  0
  "m: text with a line break, which ini cannot hold; left out"
  convert
  m.json
  --to
  ini)
# An array the trial leaves empty is no array INI writes (it holds no empty
# array), so the table that held only it is no table either: no `[s]` header
# (a regression of the chain fuzz target, a YAML table whose only member was
# a list of one multi-line text).
file(WRITE ${WORK}/ma.json "{\"s\": {\"a\": [\"x\\ny\"]}, \"k\": \"v\"}")
cv_case(
  emptied_array_ini
  0
  "s.a.0: text with a line break, which ini cannot hold; left out"
  convert
  ma.json
  --to
  ini)
cv_lacks("${cv_out}" "[s]")
cv_has("${cv_out}" "k = v")

# A name INI would write unquoted; TOML quotes it, JSON writes any name as a
# string.
file(WRITE ${WORK}/names.json "{\"Name\": 1, \"a b\": 2}")
cv_case(
  names
  0
  "a b: a name it would write unquoted"
  convert
  names.json
  --to
  ini)
cv_has("${cv_out}" "Name = 1")
cv_case(
  names_toml
  0
  "^$"
  convert
  names.json
  --to
  toml)
cv_has("${cv_out}" "\"a b\" = 2")
cv_case(
  names_json
  0
  "^$"
  convert
  names.json
  --to
  json)
cv_has("${cv_out}" "\"a b\": 2")

# What a target cannot hold is named from one table (cf_format_holds,
# D-109): an empty table, which TOML and INI write as nothing...
file(WRITE ${WORK}/et.json "{\"e\": {}, \"k\": 1}")
cv_case(
  empty_toml
  0
  "e: an empty table, which toml cannot hold; left out"
  convert
  et.json
  --to
  toml)
cv_case(
  empty_toml_strict
  1
  "e: an empty table, which toml cannot hold; left out"
  convert
  et.json
  --to
  toml
  --strict)
# ...a null YAML does write as a null, so it is not counted as text...
file(WRITE ${WORK}/yn.json "{\"a\": null, \"b\": 1}")
cv_case(
  yaml_null
  0
  "yaml carries no types: 1 value\\(s\\)"
  convert
  yn.json
  --to
  yaml)
cv_has("${cv_out}" "a: null")
# ...an empty name, which YAML would otherwise call a name it would write
# unquoted...
file(WRITE ${WORK}/en.json "{\"\": 1, \"k\": 2}")
cv_case(
  empty_name
  0
  "an empty name, which yaml cannot hold"
  convert
  en.json
  --to
  yaml)
cv_lacks("${cv_err}" "a name it would write unquoted")
# ...and a path through empty names counts their dots: the one too long is
# left out by its length, and the table beside it, at the limit, stays.
string(REPEAT "n" 254 en_long)
string(REPEAT "m" 252 en_fits)
file(
  WRITE ${WORK}/ep.json
  "{\"\": {\"\": {\"${en_long}\": {\"v\": 1}}}, \"${en_fits}\": {\"v\": 2}}")
cv_case(
  empty_name_path
  0
  "a table path too long"
  convert
  ep.json
  --to
  toml)
cv_has("${cv_out}" "[${en_fits}]")
# D-243: --compact is the shortest text the target's grammar allows, and a
# target without one is refused before the input is read.
file(WRITE ${WORK}/c.json "{\"a\": 1, \"t\": {\"b\": [1, 2]}}")
cv_case(compact_yaml 0 - convert c.json --to yaml --compact)
if(NOT cv_out STREQUAL "{a: 1,t: {b: [1,2]}}")
  message(FATAL_ERROR "compact yaml is:\n${cv_out}")
endif()
cv_case(compact_toml 0 - convert c.json --to toml --compact)
if(NOT cv_out STREQUAL "a=1\n[t]\nb=[1,2]\n")
  message(FATAL_ERROR "compact toml is:\n${cv_out}")
endif()
cv_case(compact_format 0 - format c.json --compact)
if(NOT cv_out STREQUAL "{\"a\":1,\"t\":{\"b\":[1,2]}}")
  message(FATAL_ERROR "compact format is:\n${cv_out}")
endif()
if(CBOR)
  cv_case(compact_cbor 2 "has no compact form" convert c.json --to cbor
          --compact)
endif()
# YAML, JSON and JSON5 bound each mapping key separately from its path.
set(yaml_long "k")
while(1)
  string(LENGTH "${yaml_long}" yaml_len)
  if(yaml_len GREATER_EQUAL KEY_MAX)
    break()
  endif()
  string(APPEND yaml_long "${yaml_long}")
endwhile()
string(SUBSTRING "${yaml_long}" 0 ${KEY_MAX} yaml_long)
math(EXPR yaml_key_len "${KEY_MAX} - 1")
string(SUBSTRING "${yaml_long}" 0 ${yaml_key_len} yaml_key)
file(WRITE ${WORK}/long-name.ini "[${yaml_key}]\n${yaml_long} = 1\nkept = 2\n")
if(YAML)
  cv_case(
    yaml_long_key
    0
    "a name too long, which yaml cannot hold"
    convert
    long-name.ini
    --to
    yaml
    --out
    long-name.yaml)
  cv_case(
    yaml_long_key_output
    0
    "-"
    check
    long-name.yaml)
  file(READ ${WORK}/long-name.yaml yaml_out)
  cv_has("${yaml_out}" "${yaml_key}:")
  cv_has("${yaml_out}" "kept:")
  cv_lacks("${yaml_out}" "${yaml_long}")
endif()
foreach(fmt json5 json)
  cv_case(
    ${fmt}_long_key
    0
    "a name too long, which ${fmt} cannot hold"
    convert
    long-name.ini
    --to
    ${fmt}
    --out
    long-name.${fmt})
  cv_case(
    ${fmt}_long_key_output
    0
    "-"
    check
    long-name.${fmt})
  file(READ ${WORK}/long-name.${fmt} fmt_out)
  cv_has("${fmt_out}" "kept")
  cv_lacks("${fmt_out}" "${yaml_long}")
endforeach()
# ...and a path too long for a TOML or INI writer to write and read back.
set(cv_n "n")
foreach(i RANGE 7)
  string(APPEND cv_n "${cv_n}")
endforeach()
function(cv_path_doc file inner)
  string(SUBSTRING "${cv_n}" 0 ${inner} name)
  file(WRITE ${WORK}/${file} "{\"a\": {\"${name}\": {\"k\": 1}}}")
endfunction()
set(cv_six "")
foreach(i RANGE 5)
  string(SUBSTRING "${cv_n}" 0 50 part)
  string(APPEND cv_six "{\"${part}\": ")
endforeach()
file(WRITE ${WORK}/lp.json "${cv_six}{\"k\": 1}}}}}}}")
cv_case(
  long_path
  0
  "a table path too long"
  convert
  lp.json
  --to
  ini)
cv_path_doc(p_long.json 251)
cv_case(
  path_long
  0
  "a table path too long"
  convert
  p_long.json
  --to
  ini)
cv_path_doc(p_ok.json 250)
cv_case(
  path_ok
  0
  -
  convert
  p_ok.json
  --to
  ini)
cv_lacks("${cv_err}" "path too long")

# A section met twice is one table.
file(WRITE ${WORK}/d.ini "[s]\na = 1\n[t]\nc = 0\n[s]\nb = 2\n")
cv_case(
  twice
  0
  -
  convert
  d.ini
  --to
  json)
cv_times("${cv_out}" "\"s\"" 1)
cv_has("${cv_out}" "\"a\": \"1\"")
cv_has("${cv_out}" "\"b\": \"2\"")

# Two notes, which are not findings: --strict still passes.
file(WRITE ${WORK}/c.ini "[s]\nk = 8080\n")
cv_case(
  ini_json
  0
  "note: ini can hold comments"
  convert
  c.ini
  --to
  json)
cv_has("${cv_err}" "note: ini carries no types")
cv_has("${cv_out}" "\"k\": \"8080\"")
cv_case(
  ini_json_strict
  0
  "note: ini carries no types"
  convert
  c.ini
  --to
  json
  --strict)

# ${ is written as it was read.
file(WRITE ${WORK}/r.json "{\"u\": \"\${HOME}/x\", \"v\": \"$\${y}\"}")
cv_case(
  refs
  0
  -
  convert
  r.json
  --to
  toml)
cv_times("${cv_out}" "\${HOME}/x" 1)
cv_times("${cv_out}" "$\${y}" 1)

# No extension: the content tells.
file(WRITE ${WORK}/noext "{\"a\": 1}")
cv_case(
  content
  0
  -
  convert
  noext
  --to
  toml)
cv_has("${cv_out}" "a = 1")

# format: the document in its own format, which reads back the same.
file(WRITE ${WORK}/f.json "{\"b\":1,\"a\":[1,2]}")
cv_case(
  format
  0
  "^$"
  format
  f.json
  --out
  f1.json)
execute_process(
  COMMAND ${CODEC} convert - --as json --to json --out f2.json
  WORKING_DIRECTORY ${WORK}
  INPUT_FILE ${WORK}/f1.json
  RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "format: reading it back failed: ${rc}")
endif()
execute_process(COMMAND ${CMAKE_COMMAND} -E compare_files ${WORK}/f1.json
                        ${WORK}/f2.json RESULT_VARIABLE same)
if(NOT same EQUAL 0)
  message(FATAL_ERROR "format: the rewritten document is not the same bytes")
endif()

# CBOR in a file, and on standard output, is its bytes.
if(CBOR)
  cv_case(
    cbor_to
    0
    "^$"
    convert
    a.json
    --to
    cbor
    --out
    a.cbor)
  cv_case(
    cbor_back
    0
    "^$"
    convert
    a.cbor
    --to
    json
    --out
    back.json)
  cv_case(
    cbor_same
    0
    "^$"
    convert
    a.json
    --to
    json
    --out
    same.json)
  execute_process(COMMAND ${CMAKE_COMMAND} -E compare_files ${WORK}/back.json
                          ${WORK}/same.json RESULT_VARIABLE same)
  if(NOT same EQUAL 0)
    message(FATAL_ERROR "cbor: the round trip is not the same bytes")
  endif()
  execute_process(
    COMMAND ${CODEC} convert a.json --to cbor
    WORKING_DIRECTORY ${WORK}
    OUTPUT_FILE ${WORK}/piped.cbor
    RESULT_VARIABLE rc)
  execute_process(COMMAND ${CMAKE_COMMAND} -E compare_files ${WORK}/a.cbor
                          ${WORK}/piped.cbor RESULT_VARIABLE same)
  if(NOT rc EQUAL 0 OR NOT same EQUAL 0)
    message(FATAL_ERROR "cbor: standard output is not the file's bytes")
  endif()
  # What the Guide's "Small files" says of the writer (G-11).
  file(READ "${WORK}/a.cbor" head LIMIT 1 HEX)
  if(NOT head STREQUAL "bf")
    message(FATAL_ERROR "cbor: the Guide says maps are indefinite-length")
  endif()
  file(WRITE "${WORK}/ord1.json" "{\"a\":1,\"b\":2}")
  file(WRITE "${WORK}/ord2.json" "{\"b\":2,\"a\":1}")
  foreach(ord ord1 ord2)
    execute_process(
      COMMAND ${CODEC} convert ${ord}.json --to cbor --out ${ord}.cbor
      WORKING_DIRECTORY ${WORK}
      RESULT_VARIABLE rc)
    if(NOT rc EQUAL 0)
      message(FATAL_ERROR "cbor: ${ord}.json is not converted")
    endif()
  endforeach()
  execute_process(COMMAND ${CMAKE_COMMAND} -E compare_files ${WORK}/ord1.cbor
                          ${WORK}/ord2.cbor RESULT_VARIABLE same)
  if(same EQUAL 0)
    message(FATAL_ERROR "cbor: the Guide says key order is kept")
  endif()
endif()

# MessagePack the same way (X-1): to a file and back is the same document,
# and standard output is the file's bytes.
if(MSGPACK)
  cv_case(
    msgpack_to
    0
    "^$"
    convert
    a.json
    --to
    msgpack
    --out
    a.msgpack)
  cv_case(
    msgpack_back
    0
    "^$"
    convert
    a.msgpack
    --to
    json
    --out
    mp_back.json)
  cv_case(
    msgpack_same
    0
    "^$"
    convert
    a.json
    --to
    json
    --out
    mp_same.json)
  execute_process(COMMAND ${CMAKE_COMMAND} -E compare_files ${WORK}/mp_back.json
                          ${WORK}/mp_same.json RESULT_VARIABLE same)
  if(NOT same EQUAL 0)
    message(FATAL_ERROR "msgpack: the round trip is not the same bytes")
  endif()
  execute_process(
    COMMAND ${CODEC} convert a.json --to msgpack
    WORKING_DIRECTORY ${WORK}
    OUTPUT_FILE ${WORK}/piped.msgpack
    RESULT_VARIABLE rc)
  execute_process(COMMAND ${CMAKE_COMMAND} -E compare_files ${WORK}/a.msgpack
                          ${WORK}/piped.msgpack RESULT_VARIABLE same)
  if(NOT rc EQUAL 0 OR NOT same EQUAL 0)
    message(FATAL_ERROR "msgpack: standard output is not the file's bytes")
  endif()
endif()

# And BSON (X-2).
if(BSON)
  cv_case(
    bson_to
    0
    "^$"
    convert
    a.json
    --to
    bson
    --out
    a.bson)
  cv_case(
    bson_back
    0
    "^$"
    convert
    a.bson
    --to
    json
    --out
    bson_back.json)
  cv_case(
    bson_same
    0
    "^$"
    convert
    a.json
    --to
    json
    --out
    bson_same.json)
  execute_process(COMMAND ${CMAKE_COMMAND} -E compare_files ${WORK}/bson_back.json
                          ${WORK}/bson_same.json RESULT_VARIABLE same)
  if(NOT same EQUAL 0)
    message(FATAL_ERROR "bson: the round trip is not the same bytes")
  endif()
  execute_process(
    COMMAND ${CODEC} convert a.json --to bson
    WORKING_DIRECTORY ${WORK}
    OUTPUT_FILE ${WORK}/piped.bson
    RESULT_VARIABLE rc)
  execute_process(COMMAND ${CMAKE_COMMAND} -E compare_files ${WORK}/a.bson
                          ${WORK}/piped.bson RESULT_VARIABLE same)
  if(NOT rc EQUAL 0 OR NOT same EQUAL 0)
    message(FATAL_ERROR "bson: standard output is not the file's bytes")
  endif()
endif()

# And UBJSON (X-3).
if(UBJSON)
  cv_case(
    ubjson_to
    0
    "^$"
    convert
    a.json
    --to
    ubjson
    --out
    a.ubjson)
  cv_case(
    ubjson_back
    0
    "^$"
    convert
    a.ubjson
    --to
    json
    --out
    ubjson_back.json)
  cv_case(
    ubjson_same
    0
    "^$"
    convert
    a.json
    --to
    json
    --out
    ubjson_same.json)
  execute_process(COMMAND ${CMAKE_COMMAND} -E compare_files ${WORK}/ubjson_back.json
                          ${WORK}/ubjson_same.json RESULT_VARIABLE same)
  if(NOT same EQUAL 0)
    message(FATAL_ERROR "ubjson: the round trip is not the same bytes")
  endif()
  execute_process(
    COMMAND ${CODEC} convert a.json --to ubjson
    WORKING_DIRECTORY ${WORK}
    OUTPUT_FILE ${WORK}/piped.ubjson
    RESULT_VARIABLE rc)
  execute_process(COMMAND ${CMAKE_COMMAND} -E compare_files ${WORK}/a.ubjson
                          ${WORK}/piped.ubjson RESULT_VARIABLE same)
  if(NOT rc EQUAL 0 OR NOT same EQUAL 0)
    message(FATAL_ERROR "ubjson: standard output is not the file's bytes")
  endif()
endif()

# And Smile (X-4).
if(SMILE)
  cv_case(
    smile_to
    0
    "^$"
    convert
    a.json
    --to
    smile
    --out
    a.smile)
  cv_case(
    smile_back
    0
    "^$"
    convert
    a.smile
    --to
    json
    --out
    smile_back.json)
  cv_case(
    smile_same
    0
    "^$"
    convert
    a.json
    --to
    json
    --out
    smile_same.json)
  execute_process(COMMAND ${CMAKE_COMMAND} -E compare_files ${WORK}/smile_back.json
                          ${WORK}/smile_same.json RESULT_VARIABLE same)
  if(NOT same EQUAL 0)
    message(FATAL_ERROR "smile: the round trip is not the same bytes")
  endif()
  execute_process(
    COMMAND ${CODEC} convert a.json --to smile
    WORKING_DIRECTORY ${WORK}
    OUTPUT_FILE ${WORK}/piped.smile
    RESULT_VARIABLE rc)
  execute_process(COMMAND ${CMAKE_COMMAND} -E compare_files ${WORK}/a.smile
                          ${WORK}/piped.smile RESULT_VARIABLE same)
  if(NOT rc EQUAL 0 OR NOT same EQUAL 0)
    message(FATAL_ERROR "smile: standard output is not the file's bytes")
  endif()
endif()

# D-82's bound: an anchor of 64 keys and 2,000 aliases of it.
set(yaml "base: &b\n")
foreach(i RANGE 63)
  string(APPEND yaml "  k${i}: ${i}\n")
endforeach()
foreach(i RANGE 1999)
  string(APPEND yaml "a${i}: *b\n")
endforeach()
file(WRITE ${WORK}/bomb.yaml "${yaml}")
cv_case(
  bound
  2
  "refused|alias"
  convert
  bomb.yaml
  --to
  json)

# Unusable input and options.
cv_case(
  unknown_format
  2
  "no format called 'nosuch'"
  convert
  a.json
  --to
  nosuch)
cv_case(
  read_only
  2
  "can be read but not written"
  convert
  a.json
  --to
  properties)
cv_case(
  missing
  2
  "cannot read"
  convert
  missing.json
  --to
  toml)
cv_case(
  no_to
  2
  "codec: convert <file> --to"
  convert
  a.json)
cv_case(
  format_to
  2
  "codec: format <file>"
  format
  a.json
  --to
  toml)
cv_case(
  bogus
  2
  "codec: convert <file> --to"
  convert
  a.json
  --to
  toml
  --bogus)
cv_case(
  two_inputs
  2
  "codec: convert <file> --to"
  convert
  a.json
  o.json
  --to
  toml)

# What stood bare in a file is bare when the file is rewritten in its own format,
# and what stood in quotes is in quotes: to who reads the types, two things.
if(YAML)
  file(WRITE ${WORK}/bare.yaml
       "a: true\nb: 'true'\nc: 0x1F\nd: 2020-01-02\ne: [1, '1']\nf: 'a: b'\n")
  cv_case(bare_yaml 0 "" format bare.yaml)
  foreach(line "a: true" "b: \"true\"" "c: 0x1F" "d: 2020-01-02" "- 1" "- \"1\""
               "f: \"a: b\"")
    cv_has("${cv_out}" "${line}\n")
  endforeach()
  cv_case(bare_yaml_compact 0 "" format bare.yaml --compact)
  cv_has("${cv_out}" "{a: true,b: \"true\"")
  cv_has("${cv_out}" "e: [1,\"1\"]")
endif()
if(TOML)
  file(WRITE ${WORK}/bare.toml "d = 2020-01-02\ns = '2020-01-02'\nn = nan\n")
  cv_case(bare_toml 0 "" format bare.toml)
  cv_has("${cv_out}" "d = 2020-01-02\ns = \"2020-01-02\"\nn = nan\n")
  cv_case(bare_toml_json 0 "" convert bare.toml --to json)
  cv_has("${cv_out}" "\"d\": \"2020-01-02\"")
endif()

# D-312: a table of records and the list it is on the other side.
if(CSV)
  file(WRITE ${WORK}/s.csv "name,port\nweb,80\ndb,\n")
  cv_case(csv_json 0 "carries no types" convert s.csv --to json --rows services --compact --out s.json)
  file(READ ${WORK}/s.json cv_out)
  cv_has("${cv_out}" "{\"services\":[{\"name\":\"web\",\"port\":\"80\"},{\"name\":\"db\"}]}")
  cv_case(csv_back 0 "" convert s.json --to tsv --rows services)
  cv_has("${cv_out}" "name\tport\nweb\t80\ndb\t\n") # CMake drops the CR
  cv_case(csv_no_list 2 "no list named 'rows', which csv" convert s.json --to csv)
  cv_case(csv_no_such 2 "no list named 'x'" convert s.json --to csv --rows x)
  cv_case(csv_two 2 "--rows names the list between" convert s.csv --to tsv --rows x)
  cv_case(csv_neither 2 "--rows names the list between" convert s.json --to json5 --rows x)
  file(WRITE ${WORK}/l.json "{\"rows\":[{\"a\":1,\"b\":[1]},{\"a\":null}],\"z\":1}")
  cv_case(csv_left 0 "z: .*rows.0.b: .*rows.1.a: " convert l.json --to csv)
  cv_has("${cv_out}" "a\n1\n\n")
  # A member that is there twice is its last, and this one's name is read in order.
  file(WRITE ${WORK}/twice.json "{\"rows\":[{\"x\":\"old\",\"x\":\"new\",\"y\":1}]}")
  cv_case(csv_twice 0 "" convert twice.json --to csv)
  cv_has("${cv_out}" "x,y\nnew,1\n")
  cv_case(csv_strict 1 "z: " convert l.json --to csv --strict)
  file(WRITE ${WORK}/long.csv "a,b\n1,2,3\n")
  cv_case(csv_refused 1 "long.csv:2:5: a record of more fields" convert long.csv --to json)
endif()

# D-322: JSON Lines is the same list, its tables whatever JSON's are.
if(JSONL)
  file(WRITE ${WORK}/s.jsonl "{\"n\":\"web\",\"p\":[80,81]}\n{\"n\":null}\n")
  cv_case(jsonl_json 0 "" convert s.jsonl --to json --rows services --compact --out sl.json)
  file(READ ${WORK}/sl.json cv_out)
  cv_has("${cv_out}" "{\"services\":[{\"n\":\"web\",\"p\":[80,81]},{\"n\":null}]}")
  cv_case(jsonl_back 0 "" convert sl.json --to jsonl --rows services)
  cv_has("${cv_out}" "{\"n\":\"web\",\"p\":[80,81]}\n{\"n\":null}\n")
  file(WRITE ${WORK}/m.json "{\"s\":[{\"a\":1},2],\"rows\":3}")
  cv_case(jsonl_left 0 "rows: .*s.1: " convert m.json --to jsonl --rows s)
  if(NOT "${cv_out}" STREQUAL "{\"a\":1}\n")
    message(FATAL_ERROR "jsonl_left: ${cv_out}")
  endif()
  cv_case(jsonl_strict 1 "s.1: " convert m.json --to jsonl --rows s --strict)
  cv_case(jsonl_no_list 2 "no list named 'rows', which jsonl" convert sl.json --to jsonl)
  file(WRITE ${WORK}/two.jsonl "{}\n{\"a\":\n1}\n")
  cv_case(jsonl_refused 1 "two.jsonl:2:1: an object must end" convert two.jsonl --to json)
  if(CSV)
    cv_case(jsonl_csv 2 "--rows names the list between" convert s.jsonl --to csv --rows x)
  endif()
endif()
