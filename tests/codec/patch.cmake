# `configforge patch` (C-44): the changes of a list, all of them in order or none.
#
#   -DCODEC=<the program>  -DWORK=<a directory of its own>
#   -DJSON, -DTOML, -DYAML, -DINI=ON|OFF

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

set(doc
    "{\"server\": {\"port\": 80, \"version\": \"1.10\", \"tls\": {\"on\": true}}, \"log\": {\"level\": \"hunter2\"}, \"list\": [1, 2]}"
)
file(WRITE ${WORK}/app.json "${doc}")

# In order: what an operation leaves is what the next one finds. A text stays a
# text, and a number a number.
ed(0
   "{\n  \"log\": \"5\",\n  \"list\": [\n    1,\n    {\n      \"a\": null\n    }\n  ],\n  \"server\": {\n    \"port\": 81,\n    \"version\": \"1.20\"\n  },\n  \"tls\": {\n    \"on\": true,\n    \"min\": 1.5\n  }\n}\n"
   "embedded depth: N=0" patch app.json --set /server/port=81 --set
   /server/version=1.20 --move /server/tls=/tls --set /tls/min=1.5 --set-json
   "/list=[1, {\"a\": null}]" --remove /log --set-text /log=5)
# A table that was taken out is made again, empty, and can be taken out again.
ed(0 "{\n  \"list\": [\n    1,\n    2\n  ],\n  \"log\": {\n    \"b\": {\n      \"c\": 1\n    }\n  }\n}\n" "-" patch app.json --remove
   /server --remove /log --set /log/a=1 --remove /log --set /log/b/c=1)
is(app.json "${doc}")

# The format of the output, and the document in its own place.
ed(0 "" "-" patch app.json --remove /list --out app.toml)
is(app.toml
   "\n[server]\nport = 80\nversion = \"1.10\"\ntls.on = true\n\n[log]\nlevel = \"hunter2\"\n"
)
ed(0 "" "-" patch app.toml --remove /log --remove /server/tls --in-place)
is(app.toml "\n[server]\nport = 80\nversion = \"1.10\"\n")
file(WRITE ${WORK}/w.yaml "a: 1\nv: \"1.10\"\non: true\n")
ed(0 "a: 2\nv: \"3\"\n\"on\": false\nt: \"x y\"\n" "-" patch w.yaml --set /a=2 --set /v=3
   --set /on=false --set "/t=x y")

# One that cannot be done is named, and nothing is written.
ed(2 "" "operation 2, --remove /nosuch: app.json has no '/nosuch'" patch app.json
   --set /a=1 --remove /nosuch --out w.json)
ed(2 "" "'/log/level/x' goes into a text at '/log/level'" patch app.json --set
   /log/level/x=1 --out w.json)
ed(2 "" "'/list/0' goes into an array at '/list'" patch app.json --set /list/0=1
   --out w.json)
ed(2 "" "operation 1, --move /server: '/log' is there; --remove it first" patch
   app.json --move /server=/log --out w.json)
ed(2 "" "'/server/a/b' is inside '/server'" patch app.json --move
   /server=/server/a/b --out w.json)
ed(2 "" "'server' is not a path" patch app.json --set server=1 --out w.json)
ed(2 "" "neither ~0" patch app.json --remove /a~2 --out w.json)
foreach(json "1, \"x\": 2" "{\"p\": 1}, \"v\": {\"q\": 2}" "}" "" "hunter2" "1}{")
  ed(2 "" "operation 1, --set-json /a: what follows the = is not one JSON value"
     patch app.json --set-json "/a=${json}" --out w.json)
endforeach()
ed(2 "" "operation 1, --set /b: what follows the = is no real that is held" patch
   app.json --set /b=1e999 --out w.json)
ed(1 "" "b: a null, which toml cannot hold.*w.toml" patch app.json --set /b=null
   --to toml --out w.toml)
ed(2 "" "app.toml is there; --overwrite" patch app.json --remove /log --out app.toml)
none(w.json w.toml)
is(app.toml "\n[server]\nport = 80\nversion = \"1.10\"\n")

# --dry-run checks the same, and says paths and kinds.
ed(0
   "set /server/port: an integer in the place of an integer\nset /new/deep: a text, new\nremove /log/level: a text\nmove /server/tls to /tls: a table\n4 operation(s), as json to app.json; nothing written\n"
   "-" patch app.json --set /server/port=1 --set /new/deep=x --remove /log/level
   --move /server/tls=/tls --in-place --dry-run)
is(app.json "${doc}")

if(INI)
  # What has no types is text.
  file(WRITE ${WORK}/i.ini "x = 1\n")
  ed(0 "{\n  \"x\": \"2\",\n  \"y\": \"true\"\n}\n" "-" patch i.ini --set /x=2 --set
     /y=true --to json)
endif()

# A number that a double does not hold is the one it was, and two of them are two.
file(WRITE ${WORK}/long.json
     "{\"id\": 12345678901234567890, \"r\": 3.14159265358979323846, \"a\": 1}")
file(WRITE ${WORK}/near.json "{\"id\": 12345678901234567891}")
ed(0
   "{\n  \"id\": 12345678901234567890,\n  \"r\": 3.14159265358979323846,\n  \"a\": 2\n}\n"
   "-" patch long.json --set /a=2)
ed(1 "" "/id: long.json:1 a real number, near.json:1 a real number" combine long.json
   near.json --to json)
ed(1 "" "toml does not hold every digit: 1 long number.s. are written as"
   convert long.json --to toml --strict)
ed(0 "id = 1.2345678901234567e+19\nr = 3.14159265358979323846\na = 1\n" "-" convert
   long.json --to toml)
# TOML's reader takes 39 characters of a number: one that is longer is rounded.
set(edge 1.2345678901234567890123456789012345678)
file(WRITE ${WORK}/longer.json "{\"r\": ${edge}, \"s\": ${edge}9}")
ed(0 "r = ${edge}\ns = 1.2345678901234567\n" "toml does not hold every digit: 1 long"
   convert longer.json --to toml)
ed(2 "" "operation 1, --set /b: what follows the = is no integer that is held" patch
   app.json --set /b=9223372036854775808 --out w.json)

ed(2 "" "codec: patch <file>" patch app.json)
ed(2 "" "codec: patch <file>" patch --set /a=1)
ed(2 "" "codec: patch <file>" patch app.json --set /a)
ed(2 "" "codec: patch <file>" patch app.json --remove)
ed(2 "" "codec: patch <file>" patch app.json --remove /log --out a --in-place)
ed(2 "" "codec: patch <file>" patch app.json app.json --remove /log)
ed(2 "" "codec: patch <file>" patch - --remove /log --in-place)
