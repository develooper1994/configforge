# `configforge select` (C-46) and `configforge redact` (C-47): the values that are
# named and no other, and a copy without what is not to be given away.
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
    "{\"server\": {\"port\": 80, \"tls\": {\"on\": true, \"key\": \"hunter2\"}}, \"log\": {\"level\": \"info\"}, \"list\": [\"hunter2\", {\"a\": 2}], \"e\": {}}"
)
file(WRITE ${WORK}/app.json "${doc}")

# A projection: the tables on the way are there, and nothing else of them. What is
# kept twice is there once.
ed(0
   "{\n  \"server\": {\n    \"port\": 80,\n    \"tls\": {\n      \"on\": true\n    }\n  },\n  \"log\": {\n    \"level\": \"info\"\n  }\n}\n"
   "embedded depth: N=0" select app.json --keep /server/tls/on --keep /server/port
   --keep /log/level --keep /log)
ed(1 "" "e: an empty table, which toml cannot hold" select app.json --keep /e --to toml)
ed(0 "{\n  \"e\": {}\n}\n" "-" select app.json --keep /e)
ed(0 "" "-" select app.json --keep /log --out log.toml)
is(log.toml "\n[log]\nlevel = \"info\"\n")
ed(0
   "keep /log: a table\n1 operation(s), as json to n.json; nothing written\n"
   "-" select app.json --keep /log --out n.json --dry-run)

ed(2 "" "operation 2, --keep /nosuch: app.json has no '/nosuch'" select app.json
   --keep /log --keep /nosuch --out n.json)
ed(2 "" "'/list/0' goes into an array" select app.json --keep /list/0 --out n.json)
ed(2 "" "app.json is the document itself" select app.json --keep /log --out app.json
   --overwrite)
ed(2 "" "codec: select <file>" select app.json)
ed(2 "" "codec: select <file>" select app.json --keep /log --in-place)
ed(2 "" "codec: select <file>" select app.json --remove /log)

# A mask is in the place of every value under its path, whatever it was, and the
# names stay; what is removed is not there.
ed(0
   "{\n  \"list\": [\n    \"REDACTED\",\n    {\n      \"a\": \"REDACTED\"\n    }\n  ],\n  \"server\": {\n    \"port\": 80,\n    \"tls\": {\n      \"on\": \"-\",\n      \"key\": \"-\"\n    }\n  },\n  \"log\": {\n    \"level\": \"info\"\n  },\n  \"e\": {}\n}\n"
   "-" redact app.json --mask /server/tls=- --mask /list)
ed(0 "" "-" redact app.json --remove /server/tls --remove /list --out r.json)
is(r.json
   "{\n  \"server\": {\n    \"port\": 80\n  },\n  \"log\": {\n    \"level\": \"info\"\n  },\n  \"e\": {}\n}\n"
)
ed(0
   "mask /server: 3 value(s)\nremove /list: an array\n2 operation(s), as json to n.json; nothing written\n"
   "-" redact app.json --mask /server --remove /list --out n.json --dry-run)

# A path that is not there is no redaction, and the document is not written over.
ed(2 "" "operation 1, --mask /server/tls/kye: app.json has no '/server/tls/kye'"
   redact app.json --mask /server/tls/kye --out n.json)
ed(2 "" "app.json is the document itself" redact app.json --mask /list --out app.json
   --overwrite)
ed(2 "" "codec: redact <file>" redact app.json)
ed(2 "" "codec: redact <file>" redact app.json --mask /list --in-place)
ed(2 "" "codec: redact <file>" redact app.json --set /list=1)
none(n.json)
is(app.json "${doc}")

# Of a document in a text, too, is nothing left that its reader passed over.
file(WRITE ${WORK}/twice.json
     "{\"in\": \"{\\\"p\\\": \\\"hunter2\\\", \\\"p\\\": \\\"REDACTED\\\"}\"}")
ed(0 "{\n  \"in\": \"{\\\"p\\\":\\\"REDACTED\\\"}\"\n}\n" "-" redact
   twice.json --decode /in=json --mask /in/p)
