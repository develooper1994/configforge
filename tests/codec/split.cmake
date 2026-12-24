# `configforge split` (C-42): a document taken apart, and nothing of it lost.
#
#   -DCODEC=<the program>  -DWORK=<a directory of its own>
#   -DJSON, -DTOML, -DYAML=ON|OFF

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
    "{\"x\": 1, \"server\": {\"port\": 80, \"tls\": {\"on\": true}}, \"log\": {\"level\": \"hunter2\"}, \"a/b~c\": [1, 2]}"
)
file(WRITE ${WORK}/app.json "${doc}")

# A part keeps the tables it is in; its format is --to, the extension, or the
# document's when there is none.
ed(0 "" "embedded depth: N=0" split app.json --part /server/tls=tls.toml --part
   /log=log --to yaml --part "/a~1b~0c=list" --rest rest.json)
is(tls.toml "\n[server]\ntls.on = true\n")
is(log "log:\n  level: \"hunter2\"\n")
is(list "{\n  \"a/b~c\": [\n    1,\n    2\n  ]\n}\n")
is(rest.json "{\n  \"x\": 1,\n  \"server\": {\n    \"port\": 80\n  }\n}\n")

# Combined again, they are the document.
ed(0 "" "-" combine rest.json tls.toml log list --out again.json)
ed(0 "" "-" format app.json --out app2.json)
file(READ ${WORK}/app2.json one)
is(again.json "${one}")

# A table whose every member is taken is in no rest.
ed(0 "" "-" split app.json --part /server/port=p.json --part /server/tls=q.json
   --rest r.json)
is(r.json
   "{\n  \"x\": 1,\n  \"a/b~c\": [\n    1,\n    2\n  ],\n  \"log\": {\n    \"level\": \"hunter2\"\n  }\n}\n"
)

# Refused before anything is written.
ed(1 "" "3 name\\(s\\) of app.json are in no part, the first /x; --rest" split
   app.json --part /server=w1.toml)
ed(2 "" "app.json has no '/server/nosuch'" split app.json --part
   /server/nosuch=w1.toml --rest w2.json)
ed(2 "" "'/log/level/x' goes into a text at '/log/level'" split app.json --part
   /log/level/x=w1.toml --rest w2.json)
ed(2 "" "goes into an array at '/a~1b~0c'" split app.json --part /a~1b~0c/0=w1.toml
   --rest w2.json)
ed(2 "" "'server' is not a path" split app.json --part server=w1.toml --rest w2.json)
ed(2 "" "neither ~0" split app.json --part /a~2=w1.toml --rest w2.json)
ed(2 "" "/server and /server/port overlap" split app.json --part /server=w1.toml
   --part /server/port=w3.toml --rest w2.json)
ed(2 "" "/log and /log overlap" split app.json --part /log=w1.toml --part /log=w3.toml
   --rest w2.json)
ed(2 "" "w1.json and ./w1.json are one file" split app.json --part /server=w1.json
   --rest ./w1.json)
ed(2 "" "is the document itself" split app.json --part /server=./app.json --rest
   w2.json --overwrite)
ed(2 "" "tls.toml is there; --overwrite" split app.json --part /log=w1.toml --rest
   tls.toml)
ed(2 "" "no format has this extension" split app.json --part /log=w1.nosuch --rest
   w2.json)
file(WRITE ${WORK}/null.json "{\"a\": 1, \"b\": {\"c\": null}}")
ed(1 "" "b.c: a null, which toml cannot hold.*w2.toml" split null.json --part
   /a=w1.toml --rest w2.toml)
none(w1.toml w2.json w3.toml w1.json w2.toml w1.nosuch)
is(app.json "${doc}")

# One that cannot be written takes back those before it: a new file goes, and one
# written over is as it was.
file(WRITE ${WORK}/old.json "old")
ed(2 "" "cannot write nodir/r.json.*new.json: removed again.*old.json: put back" split
   app.json --part /server=old.json --part /log=new.json --rest nodir/r.json
   --overwrite)
is(old.json "old")
none(new.json)

# Nor is one written over that cannot be read, to be put back.
if(CMAKE_HOST_UNIX)
  execute_process(COMMAND sh -c "chmod 200 old.json; test ! -r old.json"
                  WORKING_DIRECTORY ${WORK} RESULT_VARIABLE rc)
  if(rc EQUAL 0) # root reads it all the same
    ed(2 "" "nothing written: .*old.json" split app.json --part /server=old.json
       --part /log=new.json --rest w2.json --overwrite)
    none(new.json w2.json)
  endif()
  execute_process(COMMAND sh -c "chmod 644 old.json" WORKING_DIRECTORY ${WORK})
  is(old.json "old")
endif()

# What is no file is written through, and is not asked what it held.
if(UNIX)
  ed(0 "{\n  \"server\": {\n    \"port\": 80\n  }\n}\n" "-" split app.json --part /server/port=/dev/stdout --to json --rest
     through.json --overwrite)
endif()

ed(0 "/log as toml to d.toml\nthe rest as json to d\nnothing written\n" "-" split
   app.json --part /log=d.toml --rest d --dry-run)
none(d.toml d)

ed(2 "" "codec: split <file> --part" split app.json)
ed(2 "" "codec: split <file> --part" split app.json --to json --part /log=d)
ed(2 "" "codec: split <file> --part" split app.json --part /log)
ed(2 "" "codec: split <file> --part" split app.json --part /log=)
ed(2 "" "codec: split <file> --part" split app.json --rest a --rest b)
ed(2 "" "codec: split <file> --part" split app.json app.json --rest a)
