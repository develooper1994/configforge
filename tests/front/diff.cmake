# Exercise the public front door with files in a private directory.
cmake_minimum_required(VERSION 3.16)
file(MAKE_DIRECTORY "${WORK}")

# Check the status and both streams, preserving all whitespace except CRLF.
function(check expected stdout stderr)
  execute_process(
    COMMAND "${FRONT}" diff ${ARGN}
    WORKING_DIRECTORY "${WORK}"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
  string(REPLACE "\r\n" "\n" out "${out}")
  string(REPLACE "\r\n" "\n" err "${err}")
  if(out MATCHES "SENTINEL" OR err MATCHES "SENTINEL")
    message(FATAL_ERROR "diff exposed a value or input path")
  endif()
  # Set by the --all --schema cases: a value or a bound of the contract.
  if(DEFINED forbid AND out MATCHES "${forbid}")
    message(FATAL_ERROR "diff ${ARGN} printed a value or a bound: [${out}]")
  endif()
  if(NOT "${rc}" STREQUAL "${expected}"
     OR NOT out STREQUAL stdout
     OR NOT err STREQUAL stderr)
    message(FATAL_ERROR "diff ${ARGN}: expected ${expected}, got ${rc}"
                        "; out=[${out}] err=[${err}]")
  endif()
endfunction()

set(left [[{"z":true,"n":1,"s":"SENTINEL-A"}]])
set(right [[{"s":"SENTINEL-A","n":1,"z":true}]])
file(WRITE "${WORK}/a.json" "${left}")
file(WRITE "${WORK}/b.json" "${right}")
check(
  0
  ""
  ""
  a.json
  b.json)
file(WRITE "${WORK}/a.unknown" "${left}")
file(WRITE "${WORK}/b.unknown" "${right}")
check(
  0
  ""
  ""
  a.unknown
  b.unknown)
check(
  0
  ""
  ""
  --as-right
  json
  --as-left
  json
  a.unknown
  b.unknown)
if(HAVE_YAML)
  set(yaml "n: 1\ns: SENTINEL-A\nz: true\n")
  set(json [[{"s":"SENTINEL-A","n":"1","z":"true"}]])
  file(WRITE "${WORK}/a.yaml" "${yaml}")
  file(WRITE "${WORK}/a.unknown" "${yaml}")
  file(WRITE "${WORK}/b.json" "${json}")
  file(WRITE "${WORK}/b.unknown" "${json}")
  check(
    0
    ""
    ""
    a.yaml
    b.json)
  check(
    0
    ""
    ""
    --as-left
    yaml
    --as-right
    json
    a.unknown
    b.unknown)
endif()

string(REPEAT "q" 300 long)
file(
  WRITE "${WORK}/a.json"
  [[{"a":1,"a.":0,"a\"":1,"ordinary":"SENTINEL-L",]]
  [["password":"SENTINEL-P","number":2,"dup":7,"dup":8,]]
  "\"long\":\"${long}1\"}")
file(
  WRITE "${WORK}/b.json"
  [[{"a":1,"a.":"0","a\\":3,"ordinary":"SENTINEL-R",]]
  [["password":"SENTINEL-Q","number":3,"dup":8,"":false,"a\t":0,]]
  "\"long\":\"${long}2\",\"or\":4}")
set(changes
    [=[added	$[""]
added	$["a\x09"]
removed	$["a\""]
changed	$["a."]
added	$["a\\"]
changed	$["long"]
changed	$["number"]
added	$["or"]
changed	$["ordinary"]
changed	$["password"]
]=])
check(
  1
  "${changes}"
  ""
  a.json
  b.json)

set(usage "usage: configforge diff [--as-left FORMAT] [--as-right FORMAT] ")
string(APPEND usage "[--schema SCHEMA] [--] LEFT RIGHT\n")
string(APPEND usage "       configforge diff --all [--as FORMAT] [--schema SCHEMA] [--] FILE...\n")
check(0 "${usage}" "" --help)
check(2 "" "${usage}")
check(2 "" "${usage}" a.json)
check(
  2
  ""
  "${usage}"
  a.json
  b.json
  extra)
check(
  2
  ""
  "${usage}"
  --other
  a.json
  b.json)
check(2 "" "${usage}" --as-left)
check(
  2
  ""
  "${usage}"
  --as-right
  --
  a.json
  b.json)
check(
  2
  ""
  "${usage}"
  --as-left
  json
  --as-left
  json
  a.json
  b.json)
check(
  2
  ""
  "${usage}"
  a.json
  --as-right
  json
  b.json)
check(
  2
  ""
  "${usage}"
  a.json
  -)
file(WRITE "${WORK}/-" "{}")
check(
  0
  ""
  ""
  --as-left
  json
  --as-right
  json
  --
  -
  -)
set(lerr "diff: left input refused\n")
set(rerr "diff: right input refused\n")
check(
  2
  ""
  "${lerr}"
  missing-SENTINEL.json
  b.json)
check(
  2
  ""
  "${lerr}"
  --as-left
  SENTINEL
  a.json
  b.json)
check(
  2
  ""
  "${rerr}"
  --as-right
  SENTINEL
  a.json
  b.json)
foreach(bad IN ITEMS [[{"bad":SENTINEL}]] "[]")
  file(WRITE "${WORK}/bad.json" "${bad}")
  check(
    2
    ""
    "${rerr}"
    a.json
    bad.json)
endforeach()

# Nested tables are compared by their whole path.
function(
  nested
  left_text
  right_text
  expected
  stdout)
  file(WRITE "${WORK}/nl.json" "${left_text}")
  file(WRITE "${WORK}/nr.json" "${right_text}")
  check(
    ${expected}
    "${stdout}"
    ""
    nl.json
    nr.json)
endfunction()
nested([[{"z":{"password":"SENTINEL-A","k":1},"a":2}]]
       [[{"a":2,"z":{"k":1,"password":"SENTINEL-A"}}]] 0 "")
nested(
  [[{"db":{"host":"h","port":1,"old":true},"top":1}]]
  [[{"db":{"host":"h","port":2,"new":true},"top":1}]]
  1
  "added\t$[\"db\"][\"new\"]\nremoved\t$[\"db\"][\"old\"]\nchanged\t$[\"db\"][\"port\"]\n"
)
nested([[{"a":1}]] [[{"a":{"b":1}}]] 1
       "removed\t$[\"a\"]\nadded\t$[\"a\"][\"b\"]\n")
nested([[{"ab":1,"a":{"z":1}}]] [[{}]] 1
       "removed\t$[\"a\"][\"z\"]\nremoved\t$[\"ab\"]\n")
nested([[{"a.b":1}]] [[{"a":{"b":1}}]] 1
       "added\t$[\"a\"][\"b\"]\nremoved\t$[\"a.b\"]\n")
nested([[{"a":{}}]] [[{}]] 0 "")
nested([[{"":{"":1}}]] [[{"":{"":2}}]] 1 "changed\t$[\"\"][\"\"]\n")
nested([[{"a":{"q\"":1}}]] [[{"a":{"q\"":2}}]] 1
       "changed\t$[\"a\"][\"q\\\"\"]\n")
set(deep_l "1")
set(deep_r "2")
set(path "")
foreach(level RANGE 1 20)
  set(deep_l "{\"k\":${deep_l}}")
  set(deep_r "{\"k\":${deep_r}}")
  string(APPEND path "[\"k\"]")
endforeach()
nested("${deep_l}" "${deep_r}" 1 "changed\t$${path}\n")
set(deep_l "1")
foreach(level RANGE 1 40)
  set(deep_l "{\"k\":${deep_l}}")
endforeach()
file(WRITE "${WORK}/nl.json" "{}")
file(WRITE "${WORK}/nr.json" "${deep_l}")
check(
  2
  ""
  "${rerr}"
  nl.json
  nr.json)
if(HAVE_YAML)
  file(WRITE "${WORK}/ny.yaml" "a:\n  b: x\n  c: y\n")
  file(WRITE "${WORK}/nj.json" [[{"a":{"c":"y","b":"x"}}]])
  check(
    0
    ""
    ""
    ny.yaml
    nj.json)
endif()

# A named scalar array is compared in order as one value at its path.
nested([[{"db":{"peers":["SENTINEL-A",2],"port":1}}]]
       [[{"db":{"port":1,"peers":["SENTINEL-A",2]}}]] 0 "")
nested([[{"db":{"peers":["SENTINEL-A",2]},"port":1}]]
       [[{"db":{"peers":[2,"SENTINEL-A"]},"port":2}]] 1
       "changed\t$[\"db\"][\"peers\"]\nchanged\t$[\"port\"]\n")
nested([[{"a":[1]}]] [[{"a":["1"]}]] 1 "changed\t$[\"a\"]\n")
nested([[{"a":[1]}]] [[{"a":[1,2]}]] 1 "changed\t$[\"a\"]\n")
nested([[{"a":[]}]] [[{"a":[]}]] 0 "")
nested([[{}]] [[{"a":[]}]] 1 "added\t$[\"a\"]\n")
nested([[{"a":[]}]] [[{}]] 1 "removed\t$[\"a\"]\n")
nested([[{"a":1}]] [[{"a":[1]}]] 1 "changed\t$[\"a\"]\n")
nested([[{"a":[1,2],"a":[3]}]] [[{"a":[3]}]] 0 "")
nested([[{"a":[1],"a":2}]] [[{"a":2}]] 0 "")
nested([[{"a":2,"a":[1]}]] [[{"a":[1]}]] 0 "")
if(HAVE_YAML)
  file(WRITE "${WORK}/ny.yaml"
       "db:\n  peers:\n    - SENTINEL-A\n    - localhost\n")
  file(WRITE "${WORK}/nj.json" [[{"db":{"peers":["SENTINEL-A","localhost"]}}]])
  check(
    0
    ""
    ""
    ny.yaml
    nj.json)
endif()

# An array whose elements are all tables is compared element by element;
# an element is named by its index, and each member by its path.
nested([=[{"a":[{"x":1},{"x":2}]}]=] [=[{"a":[{"x":1},{"x":2}]}]=] 0 "")
nested([=[{"a":[{"x":1},{"x":2}]}]=] [=[{"a":[{"x":1},{"x":3}]}]=] 1
       "changed	$[\"a\"][1][\"x\"]
")
nested([=[{"a":[{"x":1}]}]=] [=[{"a":[{"x":1},{"x":2}]}]=] 1
       "added	$[\"a\"][1][\"x\"]
")
nested([=[{"a":[{"x":1},{"x":2}]}]=] [=[{"a":[{"x":1}]}]=] 1
       "removed	$[\"a\"][1][\"x\"]
")
nested(
  [=[{"a":[{"x":1},{"x":2}]}]=]
  [=[{"a":[{"x":2},{"x":1}]}]=]
  1
  "changed	$[\"a\"][0][\"x\"]
changed	$[\"a\"][1][\"x\"]
")
set(el_l "")
set(el_r "")
foreach(k RANGE 0 10)
  set(v "${k}")
  if(k EQUAL 2 OR k EQUAL 10)
    set(v "99")
  endif()
  string(APPEND el_l "{\"x\":${k}},")
  string(APPEND el_r "{\"x\":${v}},")
endforeach()
string(REGEX REPLACE ",$" "" el_l "${el_l}")
string(REGEX REPLACE ",$" "" el_r "${el_r}")
nested("{\"a\":[${el_l}]}" "{\"a\":[${el_r}]}" 1 "changed	$[\"a\"][2][\"x\"]
changed	$[\"a\"][10][\"x\"]
")
nested([=[{"a":[{"x":1,"y":2}]}]=] [=[{"a":[{"y":2,"x":1}]}]=] 0 "")
nested(
  [=[{"a":[{"p":[1,2],"t":{"k":1}}]}]=]
  [=[{"a":[{"p":[1,3],"t":{"k":2}}]}]=]
  1
  "changed	$[\"a\"][0][\"p\"]
changed	$[\"a\"][0][\"t\"][\"k\"]
")
nested([=[{"db":{"hosts":[{"n":1}]}}]=] [=[{"db":{"hosts":[{"n":2}]}}]=] 1
       "changed	$[\"db\"][\"hosts\"][0][\"n\"]
")
nested([=[{"a":[1]}]=] [=[{"a":[{"x":1}]}]=] 1 "changed	$[\"a\"]
added	$[\"a\"][0][\"x\"]
")
nested([=[{"a":[{"x":1}]}]=] [=[{}]=] 1 "removed	$[\"a\"]
removed	$[\"a\"][0][\"x\"]
")
nested([=[{"a":[{}]}]=] [=[{}]=] 1 "removed	$[\"a\"]
")
nested([=[{"a":[{}]}]=] [=[{"a":[{},{}]}]=] 0 "")
nested([=[{"a":[{"k":"SENTINEL-A"}]}]=] [=[{"a":[{"k":"SENTINEL-B"}]}]=] 1
       "changed	$[\"a\"][0][\"k\"]
")
foreach(
  bad IN
  ITEMS [=[{"a":[{"x":1},2]}]=]
        [=[{"a":[1,{"x":1}]}]=]
        [=[{"a":[{"x":[{"y":1}]}]}]=]
        [=[{"a":[{"x":1}],"a":[{"y":1}]}]=]
        [=[{"a":[{"x":1}],"a":2}]=]
        [=[{"a":2,"a":[{"x":1}]}]=])
  file(WRITE "${WORK}/bad.json" "${bad}")
  check(
    2
    ""
    "${rerr}"
    a.json
    bad.json)
endforeach()
if(HAVE_YAML)
  file(
    WRITE "${WORK}/ny.yaml"
    "a:
  - x: s
  - x: t
")
  file(WRITE "${WORK}/nj.json" [=[{"a":[{"x":"s"},{"x":"t"}]}]=])
  check(
    0
    ""
    ""
    ny.yaml
    nj.json)
endif()

# Each inner array is one value at its indexed path.
file(WRITE "${WORK}/matrix.json" [=[{"m":[[1,2],[3]],"secret":"SENTINEL"}]=])
file(WRITE "${WORK}/matrix-changed.json"
     [=[{"m":[[1,2],[4]],"secret":"SENTINEL"}]=])
file(WRITE "${WORK}/matrix-added.json"
     [=[{"m":[[1,2],[3],[5]],"secret":"SENTINEL"}]=])
file(WRITE "${WORK}/matrix-absent.json" [=[{"secret":"SENTINEL"}]=])
file(WRITE "${WORK}/matrix-flat.json" [=[{"m":[1],"secret":"SENTINEL"}]=])
file(WRITE "${WORK}/matrix-one.json" [=[{"m":[[1]],"secret":"SENTINEL"}]=])
file(WRITE "${WORK}/matrix-empty.json" [=[{"m":[[]],"secret":"SENTINEL"}]=])
file(WRITE "${WORK}/matrix-empty-two.json"
     [=[{"m":[[],[]],"secret":"SENTINEL"}]=])

check(
  0
  ""
  ""
  matrix.json
  matrix.json)
check(
  1
  "changed\t$[\"m\"][1]\n"
  ""
  matrix.json
  matrix-changed.json)
check(
  1
  "added\t$[\"m\"][2]\n"
  ""
  matrix.json
  matrix-added.json)
check(
  1
  "removed\t$[\"m\"]\nremoved\t$[\"m\"][0]\nremoved\t$[\"m\"][1]\n"
  ""
  matrix.json
  matrix-absent.json)
check(
  1
  "changed\t$[\"m\"]\nadded\t$[\"m\"][0]\n"
  ""
  matrix-flat.json
  matrix-one.json)
check(
  1
  "added\t$[\"m\"][1]\n"
  ""
  matrix-empty.json
  matrix-empty-two.json)

if(HAVE_YAML)
  file(WRITE "${WORK}/matrix.yaml"
       "m:\n  - [!!int 1, !!int 2]\n  - [!!int 3]\nsecret: SENTINEL\n")
  check(
    0
    ""
    ""
    matrix.yaml
    matrix.json)
endif()

foreach(
  bad IN
  ITEMS [=[{"m":[[1],2],"secret":"SENTINEL"}]=]
        [=[{"m":[1,[2]],"secret":"SENTINEL"}]=]
        [=[{"m":[[[1]]],"secret":"SENTINEL"}]=]
        [=[{"m":[[{"a":1}]],"secret":"SENTINEL"}]=]
        [=[{"a":[{"m":[[1]]}],"secret":"SENTINEL"}]=]
        [=[[[1,"SENTINEL"]]]=]
        [=[{"m":[[1]],"m":[[2]],"secret":"SENTINEL"}]=])
  file(WRITE "${WORK}/matrix-bad.json" "${bad}")
  check(
    2
    ""
    "${lerr}"
    matrix-bad.json
    matrix.json)
endforeach()

# --schema: a key the contract gives a unit is compared by its value in it.
file(COPY "${CMAKE_CURRENT_LIST_DIR}/units.schema.json" DESTINATION "${WORK}")
function(unit_case expected stdout left right)
  file(WRITE "${WORK}/ul.json" "${left}")
  file(WRITE "${WORK}/ur.json" "${right}")
  check(
    ${expected}
    "${stdout}"
    ""
    --schema
    units.schema.json
    ul.json
    ur.json)
endfunction()
unit_case(0 "" [[{"timeout":"30s","x":"SENTINEL"}]] [[{"timeout":30000,"x":"SENTINEL"}]])
unit_case(0 "" [[{"timeout":"30s"}]] [[{"timeout":"30000ms"}]])
unit_case(0 "" [[{"timeout":"1m30s"}]] [[{"timeout":"90s"}]])
unit_case(1 "changed\t$[\"timeout\"]\n" [[{"timeout":"30s"}]] [[{"timeout":"31s"}]])
unit_case(0 "" [[{"cache":{"limit":"1MiB"}}]] [[{"cache":{"limit":1048576}}]])
unit_case(1 "changed\t$[\"cache\"][\"limit\"]\n" [[{"cache":{"limit":"1MiB"}}]]
          [[{"cache":{"limit":"1MB"}}]])
unit_case(1 "changed\t$[\"timeout\"]\n" [[{"timeout":"soon"}]] [[{"timeout":30}]])
unit_case(1 "changed\t$[\"retries\"]\n" [[{"retries":"3"}]] [[{"retries":3}]])
# The flags (D-115): a third field says what the contract says of the key.
function(flag_case line left right)
  unit_case(1 "${line}" "${left}" "${right}")
endfunction()
flag_case("changed\t$[\"port\"]\tout-of-range\n" [[{"port":8080,"x":"SENTINEL"}]]
          [[{"port":70000,"x":"SENTINEL"}]])
flag_case("changed\t$[\"port\"]\n" [[{"port":8080,"x":"SENTINEL"}]]
          [[{"port":9090,"x":"SENTINEL"}]])
flag_case("added\t$[\"port\"]\tout-of-range\n" [[{"x":"SENTINEL"}]]
          [[{"port":0,"x":"SENTINEL"}]])
flag_case("removed\t$[\"port\"]\n" [[{"port":99999,"x":"SENTINEL"}]] [[{"x":"SENTINEL"}]])
flag_case("changed\t$[\"level\"]\tout-of-range\n" [[{"level":"info","x":"SENTINEL"}]]
          [[{"level":"trace","x":"SENTINEL"}]])
flag_case("changed\t$[\"level\"]\n" [[{"level":"info","x":"SENTINEL"}]]
          [[{"level":"warn","x":"SENTINEL"}]])
flag_case("changed\t$[\"password\"]\tsecret\n" [[{"password":"SENTINEL-1"}]]
          [[{"password":"SENTINEL-2"}]])
flag_case("added\t$[\"password\"]\tsecret\n" [[{"x":"SENTINEL"}]] [[{"password":"SENTINEL","x":"SENTINEL"}]])
flag_case("removed\t$[\"password\"]\tsecret\n" [[{"password":"SENTINEL","x":"SENTINEL"}]] [[{"x":"SENTINEL"}]])
flag_case("changed\t$[\"pin\"]\tout-of-range,secret\n" [[{"pin":1234}]] [[{"pin":12}]])
flag_case("changed\t$[\"pin\"]\tsecret\n" [[{"pin":1234}]] [[{"pin":4321}]])
flag_case("changed\t$[\"timeout\"]\tout-of-range\n" [[{"timeout":"30s"}]] [[{"timeout":"25h"}]])
flag_case("changed\t$[\"timeout\"]\n" [[{"timeout":"30s"}]] [[{"timeout":"soon"}]])
flag_case("changed\t$[\"hosts\"]\tout-of-range\n" [[{"hosts":[1,2]}]] [[{"hosts":[1,20]}]])
flag_case("changed\t$[\"hosts\"]\n" [[{"hosts":[1,2]}]] [[{"hosts":[1,3]}]])
flag_case("changed\t$[\"other\"]\n" [[{"other":1,"x":"SENTINEL"}]] [[{"other":99999,"x":"SENTINEL"}]])
flag_case("changed\t$[\"a.b\"]\n" [[{"a.b":1}]] [[{"a.b":99999}]])
# The same files without --schema: no third field anywhere.
file(WRITE "${WORK}/ul.json" [[{"port":8080,"pin":1234,"password":"SENTINEL-1"}]])
file(WRITE "${WORK}/ur.json" [[{"port":70000,"pin":12,"password":"SENTINEL-2"}]])
check(
  1
  "changed\t$[\"password\"]\nchanged\t$[\"pin\"]\nchanged\t$[\"port\"]\n"
  ""
  ul.json
  ur.json)
# Without --schema nothing changes.
file(WRITE "${WORK}/ul.json" [[{"timeout":"30s"}]])
file(WRITE "${WORK}/ur.json" [[{"timeout":30000}]])
check(
  1
  "changed\t$[\"timeout\"]\n"
  ""
  ul.json
  ur.json)
# An unreadable contract: refused before any file is read.
execute_process(
  COMMAND "${FRONT}" diff --schema nope.json ul.json ur.json
  WORKING_DIRECTORY "${WORK}"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err)
if(NOT rc EQUAL 2
   OR NOT out STREQUAL ""
   OR NOT err MATCHES "^diff: schema refused: ")
  message(FATAL_ERROR "diff --schema nope.json: rc=${rc} out=[${out}] err=[${err}]")
endif()
check(
  2
  ""
  "${usage}"
  --schema
  units.schema.json
  --schema
  units.schema.json
  ul.json
  ur.json)
if(HAVE_YAML)
  file(WRITE "${WORK}/ul.yaml" "timeout: 30s\n")
  check(
    0
    ""
    ""
    --schema
    units.schema.json
    ul.yaml
    ur.json)
endif()

# --all: drift over N files (D-117), positions never names, no value.
function(hfile n level flag)
  set(body "\"log\":{\"level\":\"${level}\"},\"s\":\"SENTINEL-H\"")
  if(flag)
    string(APPEND body ",\"feature\":{\"flag\":true}")
  endif()
  file(WRITE "${WORK}/h${n}.json" "{${body}}")
endfunction()
foreach(n 1 2 3 4 5)
  hfile(${n} info ON)
endforeach()
set(h h1.json h2.json h3.json h4.json h5.json)
check(0 "" "" --all ${h})
hfile(3 debug ON)
check(1 "drift\t$[\"log\"][\"level\"]\t3\t1,2,4,5\n" "" --all ${h})
hfile(3 info ON)
hfile(5 info OFF)
check(1 "drift\t$[\"feature\"][\"flag\"]\t-5\t1,2,3,4\n" "" --all ${h})
hfile(3 debug ON)
check(
  1
  "drift\t$[\"feature\"][\"flag\"]\t-5\t1,2,3,4\ndrift\t$[\"log\"][\"level\"]\t3\t1,2,4,5\n"
  ""
  --all
  ${h})
hfile(4 warn ON)
hfile(5 info ON)
check(
  1
  "drift\t$[\"log\"][\"level\"]\t3\t4\t1,2,5\n"
  ""
  --all
  ${h})
hfile(5 warn ON)
check(
  1
  "drift\t$[\"log\"][\"level\"]\t3\t1,2\t4,5\n"
  ""
  --all
  ${h})
hfile(2 debug ON)
hfile(5 info ON)
hfile(4 warn ON)
hfile(1 info ON)
# groups: 1,5 / 2,3 / 4 -> 4 first, then ties by first file
check(
  1
  "drift\t$[\"log\"][\"level\"]\t4\t1,5\t2,3\n"
  ""
  --all
  ${h})
# One group per input, including an absent key at the last position.
foreach(n RANGE 1 4)
  file(WRITE "${WORK}/u${n}.json" "{\"k\":${n}}")
endforeach()
file(WRITE "${WORK}/u5.json" "{}")
check(1 "drift\t$[\"k\"]\t1\t2\t3\t4\t-5\n" ""
      --all u1.json u2.json u3.json u4.json u5.json)
file(WRITE "${WORK}/t1.json" [=[{"a":[1,2],"h":[{"n":1}],"m":[[1],[2]],"s":"SENTINEL"}]=])
file(WRITE "${WORK}/t2.json" [=[{"a":[1,2],"h":[{"n":1}],"m":[[1],[2]],"s":"SENTINEL"}]=])
file(WRITE "${WORK}/t3.json" [=[{"a":[2,1],"h":[{"n":2}],"m":[[1],[3]],"s":"SENTINEL"}]=])
check(
  1
  "drift\t$[\"a\"]\t3\t1,2\ndrift\t$[\"h\"][0][\"n\"]\t3\t1,2\ndrift\t$[\"m\"][1]\t3\t1,2\n"
  ""
  --all
  t1.json
  t2.json
  t3.json)
file(WRITE "${WORK}/c1.cfg" [[{"k":1}]])
file(WRITE "${WORK}/c2.cfg" [[{"k":2}]])
check(1 "drift\t$[\"k\"]\t1\t2\n" "" --all --as json c1.cfg c2.cfg)
check(1 "drift\t$[\"k\"]\t1\t2\n" "" --all --as json -- c1.cfg c2.cfg)
if(HAVE_YAML)
  file(WRITE "${WORK}/y1.yaml" "k: 1\n")
  file(WRITE "${WORK}/y2.json" [[{"k":"2"}]])
  check(1 "drift\t$[\"k\"]\t1\t2\n" "" --all y1.yaml y2.json)
endif()
file(WRITE "${WORK}/bad3.json" "{")
check(2 "" "diff: input 3 refused\n" --all h1.json h2.json bad3.json)
check(2 "" "diff: input 3 refused\n" --all h1.json h2.json missing.json)
check(2 "" "diff: at least 2 and at most 1024 files\n" --all h1.json)
check(2 "" "diff: at least 2 and at most 1024 files\n" --all)
set(many)
foreach(n RANGE 1 1025)
  list(APPEND many h1.json)
endforeach()
check(2 "" "diff: at least 2 and at most 1024 files\n" --all ${many})
check(2 "" "${usage}" --all --as-left json h1.json h2.json)
check(2 "" "${usage}" --all --as-right json h1.json h2.json)
check(2 "" "${usage}" --all --as json --as json h1.json h2.json)
check(2 "" "${usage}" h1.json --all h2.json)
check(2 "" "${usage}" --as json --all h1.json h2.json)

# --all --schema: which files hold a value the contract refuses, and whether
# the key is secret (C-12, D-247); positions only, never a value or a bound.
file(COPY "${CMAKE_CURRENT_LIST_DIR}/units.schema.json" DESTINATION "${WORK}")
function(sfiles)
  set(n 0)
  foreach(body IN LISTS ARGN)
    math(EXPR n "${n} + 1")
    if(body STREQUAL "")
      file(WRITE "${WORK}/s${n}.json" "{\"note\":\"SENTINEL\"}")
    else()
      file(WRITE "${WORK}/s${n}.json" "{${body},\"note\":\"SENTINEL\"}")
    endif()
  endforeach()
endfunction()
set(s s1.json s2.json s3.json s4.json s5.json)
set(contract --all --schema units.schema.json)
set(forbid "1000|9999|65535|70000|3600|25h|trace")
set(p8080 "\"port\":8080")
set(p70000 "\"port\":70000")
sfiles("${p8080}" "${p8080}" "${p70000}" "${p8080}" "${p8080}")
check(1 "drift\t$[\"port\"]\t3\t1,2,4,5\tout-of-range=3\n" "" ${contract} ${s})
check(1 "drift\t$[\"port\"]\t3\t1,2,4,5\n" "" --all ${s})
sfiles("${p8080}" "${p8080}" "${p70000}" "${p8080}" "${p70000}")
check(1 "drift\t$[\"port\"]\t3,5\t1,2,4\tout-of-range=3,5\n" "" ${contract} ${s})
sfiles("\"password\":\"SENTINEL-1\"" "\"password\":\"SENTINEL-2\""
       "\"password\":\"SENTINEL-3\"" "\"password\":\"SENTINEL-4\""
       "\"password\":\"SENTINEL-5\"")
check(1 "drift\t$[\"password\"]\t1\t2\t3\t4\t5\tsecret\n" "" ${contract} ${s})
check(1 "drift\t$[\"password\"]\t1\t2\t3\t4\t5\n" "" --all ${s})
sfiles("\"pin\":1111" "\"pin\":12" "\"pin\":3333" "\"pin\":4444" "\"pin\":5555")
check(1 "drift\t$[\"pin\"]\t1\t2\t3\t4\t5\tout-of-range=2\tsecret\n" ""
      ${contract} ${s})
sfiles("\"timeout\":\"3600s\"" "\"timeout\":\"3600s\"" "\"timeout\":\"1h\""
       "\"timeout\":\"1h\"" "\"timeout\":\"25h\"")
check(1 "drift\t$[\"timeout\"]\t5\t1,2,3,4\tout-of-range=5\n" "" ${contract} ${s})
check(1 "drift\t$[\"timeout\"]\t5\t1,2\t3,4\n" "" --all ${s})
sfiles("\"level\":\"info\",\"other\":1" "\"level\":\"info\",\"other\":2"
       "\"level\":\"trace\",\"other\":3" "\"level\":\"info\",\"other\":4"
       "\"level\":\"info\",\"other\":5")
check(
  1
  "drift\t$[\"level\"]\t3\t1,2,4,5\tout-of-range=3\ndrift\t$[\"other\"]\t1\t2\t3\t4\t5\n"
  ""
  ${contract}
  ${s})
sfiles("${p8080}" "${p8080}" "${p70000}" "${p8080}" "")
check(1 "drift\t$[\"port\"]\t3\t-5\t1,2,4\tout-of-range=3\n" "" ${contract} ${s})
check(1 "drift\t$[\"port\"]\t3\t-5\t1,2,4\n" "" --all ${s})
# Every file agrees, all out of range: not drift (gen check's question).
sfiles("${p70000}" "${p70000}" "${p70000}" "${p70000}" "${p70000}")
check(0 "" "" ${contract} ${s})
# The schema limits every list member; a type refusal is not a range result.
sfiles([=["hosts":[1,22]]=] [=["hosts":[1,2]]=] [=["hosts":[1,2]]=]
       [=["hosts":[1,23]]=] "")
check(1 "drift\t$[\"hosts\"]\t1\t4\t-5\t2,3\tout-of-range=1,4\n"
      "" ${contract} ${s})
sfiles([=["pin":"SENTINEL"]=] [=["pin":1111]=] [=["pin":1111]=]
       [=["pin":1111]=] [=["pin":1111]=])
check(1 "drift\t$[\"pin\"]\t1\t2,3,4,5\tsecret\n" "" ${contract} ${s})
# One schema lookup per path must not treat a literal dot as nesting or
# judge a missing scalar when a file has an object at that same path.
sfiles([=["cache":{"limit":"1024B"},"cache.limit":"1024B","pin":12]=]
       [=["cache":{"limit":"1KiB"},"cache.limit":"1KiB","pin":{"x":1}]=]
       [=["cache":{"limit":"1KiB"},"cache.limit":"1KiB","pin":1234]=])
check(
  1
  "drift\t$[\"cache.limit\"]\t1\t2,3\ndrift\t$[\"pin\"]\t1\t-2\t3\tout-of-range=1\tsecret\ndrift\t$[\"pin\"][\"x\"]\t2\t-1,3\n"
  ""
  ${contract}
  s1.json s2.json s3.json)
unset(forbid)
check(2 "" "${usage}" --all --schema units.schema.json --schema units.schema.json
      s1.json s2.json)
check(2 "" "${usage}" --all --schema)
# The contract is read before any file: a refused one stops the run.
check(2 "" "diff: schema refused: cannot open 'missing.json'\n" --all --schema
      missing.json s1.json s2.json)
check(2 "" "diff: schema refused: cannot open 'missing.json'\n" --all --schema
      missing.json s1.json missing-input.json)

# Remove the temporary inputs written only by the schema comparison cases.
foreach(name IN LISTS s)
  file(REMOVE "${WORK}/${name}")
endforeach()

# A name met again: a table reopened is one table, and anything else is
# replaced by the later one, with all that was under it.
function(same_as written means)
  file(WRITE "${WORK}/written.json" "${written}")
  file(WRITE "${WORK}/means.json" "${means}")
  check(
    0
    ""
    ""
    written.json
    means.json)
  check(
    0
    ""
    ""
    --all
    written.json
    means.json)
endfunction()
same_as([[{"a":{"x":1},"a":2}]] [[{"a":2}]])
same_as([[{"a":2,"a":{"x":1}}]] [[{"a":{"x":1}}]])
same_as([[{"a":{"x":1},"a":{"y":2}}]] [[{"a":{"x":1,"y":2}}]])
same_as([[{"a":{"x":1},"a":2,"a":{"y":3}}]] [[{"a":{"y":3}}]])
same_as([[{"a":{"b":{"c":1}},"a":{"b":2}}]] [[{"a":{"b":2}}]])
same_as([[{"a":{"x":1},"a":{}}]] [[{"a":{"x":1}}]])
same_as([[{"a":1,"a":{}}]] [[{}]])
same_as([=[{"a":[1],"a":{"x":1}}]=] [[{"a":{"x":1}}]])
same_as([=[{"a":{"x":1},"a":[1]}]=] [=[{"a":[1]}]=])
same_as([=[{"h":[{"a":{"x":1},"a":2}]}]=] [=[{"h":[{"a":2}]}]=])
file(WRITE "${WORK}/written.json" [[{"a":{"x":1},"a":2}]])
file(WRITE "${WORK}/means.json" [[{"a":3}]])
check(1 "changed\t$[\"a\"]\n" "" written.json means.json)
# An array of tables is a name's one definition, whichever comes first.
foreach(twice [=[{"a":{"x":1},"a":[{"y":1}]}]=]
              [=[{"a":[{"y":1}],"a":{"x":1}}]=] [=[{"a":[[1]],"a":{}}]=])
  file(WRITE "${WORK}/written.json" "${twice}")
  check(2 "" "${lerr}" written.json means.json)
endforeach()

# Memory follows the input: entries of one deep table share its path.
string(REPEAT "{\"a\":" 29 open)
string(REPEAT "}" 29 close)
string(REPEAT "\"k\":1," 20000 keys)
file(WRITE "${WORK}/deep.json" "${open}{${keys}\"k\":1}${close}")
check(
  0
  ""
  ""
  deep.json
  deep.json)

# An input that does need more is refused with the reason: in CBOR an empty
# array is one byte.
# A shell command is one string, however long.
# cmake-lint: disable=C0301
if(HAVE_CBOR AND CMAKE_HOST_UNIX)
  execute_process(
    COMMAND
      sh -c
      "{ printf '\\241\\141a\\232\\000\\001\\206\\240'; head -c 100000 /dev/zero | LC_ALL=C tr '\\000' '\\200'; } > empties.cbor"
    WORKING_DIRECTORY "${WORK}"
    RESULT_VARIABLE rc)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "could not write empties.cbor")
  endif()
  set(why
      "it needs more memory than 1 MiB and 64 bytes for each of its bytes\n")
  check(2 "" "diff: left input refused: ${why}" empties.cbor means.json)
  check(2 "" "diff: right input refused: ${why}" means.json empties.cbor)
  check(2 "" "diff: input 2 refused: ${why}" --all means.json empties.cbor)
endif()
