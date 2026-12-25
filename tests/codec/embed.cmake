# Texts that are documents (C-48, D-268), opened where an option says so.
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

# The one there is most of: a ConfigMap, whose texts are an application's files.
set(json_text "{\"server\": {\"port\": 80}, \"key\": \"hunter2\"}\n")
file(
  WRITE ${WORK}/map.yaml
  "kind: ConfigMap\ndata:\n  app.json: |\n    {\"server\": {\"port\": 80}, \"key\": \"hunter2\"}\n  log.toml: |\n    # kept\n    level = 'info'\n  bad.json: '{'\n"
)
file(READ ${WORK}/map.yaml map)

# Without an option no text is looked at: one that is no JSON is a text like others.
ed(0 "a: 1\n" "embedded depth: N=0 \\(outer document only\\)" patch map.yaml --remove
   /kind --remove /data --set /a=1)
ed(2 "" "'/data/app.json/key' goes into a text at '/data/app.json'" patch map.yaml
   --remove /data/app.json/key)

# Opened, changed and a text again; one with no change is the text it was, with its
# comment, and one that was one line is one still.
ed(0
   "kind: ConfigMap\ndata:\n  \"app.json\": \"{\\\"key\\\":\\\"hunter2\\\",\\\"server\\\":{\\\"port\\\":81}}\\n\"\n  \"log.toml\": \"# kept\\nlevel = 'info'\\n\"\n  \"bad.json\": \"{\"\n"
   "N=1 .*2 embedded document.s. opened, 1 deep" patch map.yaml --decode
   /data/app.json=json --decode /data/log.toml=toml --set /data/app.json/server/port=81)
# --promote leaves it a table.
ed(0
   "{\n  \"kind\": \"ConfigMap\",\n  \"data\": {\n    \"app.json\": {\n      \"key\": \"hunter2\",\n      \"server\": {\n        \"port\": 80\n      }\n    }\n  }\n}\n"
   "-" select map.yaml --promote /data/app.json=json --keep /kind --keep
   /data/app.json --to json)
ed(0 "-" "codec convert: 1 embedded document" convert map.yaml --to toml
   --promote /data/app.json=json)

# What a part takes out of an opened document is a document in a text there too, so
# that the parts and the rest are the whole again.
ed(0 "" "-" split map.yaml --decode /data/app.json=json --part
   /data/app.json/server=part.yaml --rest rest.yaml)
is(part.yaml
   "data:\n  \"app.json\": \"{\\\"server\\\":{\\\"port\\\":80}}\\n\"\n"
)
ed(1 "" "/data/app.json: rest.yaml:[0-9]+ a text, part.yaml:2 a text" combine
   rest.yaml part.yaml --to yaml)
ed(0 "" "2 embedded document" combine rest.yaml part.yaml --decode /data/app.json=json
   --out whole.yaml)
ed(0 "" "-" convert map.yaml --to json --promote /data/app.json=json --out a.json)
ed(0 "" "-" convert whole.yaml --to json --promote /data/app.json=json --out
   b.json)
file(READ ${WORK}/a.json a)
is(b.json "${a}")

# Compared by what is in them, and not by their spaces.
file(WRITE ${WORK}/x.json "{\"in\": \"{\\\"a\\\":1}\"}")
file(WRITE ${WORK}/y.json "{\"in\": \"{ \\\"a\\\" : 1 }\"}")
file(WRITE ${WORK}/z.json "{\"in\": {\"b\": 2}}")
file(WRITE ${WORK}/o.json "{\"o\": 1}")
ed(1 "" "/in: x.json:1 a text, y.json:1 a text" combine x.json y.json --to json)
ed(0 "{\n  \"in\": \"{\\\"a\\\":1}\",\n  \"o\": 1\n}\n" "-" combine x.json y.json o.json
   --to json --decode /in=json)
ed(2 "" "a text in one document and a table in another; --promote" combine x.json
   z.json --to json --decode /in=json)
ed(0 "{\n  \"in\": {\n    \"a\": 1,\n    \"b\": 2\n  }\n}\n" "-" combine x.json z.json
   --to json --promote /in=json)
ed(2 "" "no document has a text at /in" combine o.json z.json --to json --decode
   /in=json)

# Five formats, one in another, each boundary named: built from the inside, and
# changed in the innermost.
if(INI)
  file(WRITE ${WORK}/5.json "{\"v\": 1}")
  file(READ ${WORK}/5.json inner)
  set(outer json)
  set(path "")
  set(level 5)
  foreach(format ini toml yaml json)
    math(EXPR level "${level} - 1")
    file(WRITE ${WORK}/seed.json "{\"t\": {\"keep\": \"x\"}}")
    ed(0 "" "-" patch seed.json --set-text "/t/in=${inner}" --to ${format} --out
       ${level}.${format})
    file(READ ${WORK}/${level}.${format} inner)
  endforeach()
  set(chain
      --decode /t/in/t/in/t/in/t/in=json --decode /t/in=yaml --decode
      /t/in/t/in/t/in=ini --decode /t/in/t/in=toml)
  ed(2 "" "/t/in/t/in is 2 documents deep, and the embedded depth is 1" patch 1.json
     ${chain} --set /t/in/t/in/t/in/t/in/v=2 --out n.json)
  foreach(depth auto 4 16)
    ed(0 "" "4 embedded document.s. opened, 4 deep" patch 1.json ${chain}
       --embedded-depth ${depth} --set /t/in/t/in/t/in/t/in/v=2 --out n${depth}.json)
    ed(0 "{\n  \"t\": {\n    \"in\": {\n      \"t\": {\n        \"in\": {\n          \"t\": {\n            \"in\": {\n              \"t\": {\n                \"in\": {\n                  \"v\": 2\n                }\n              }\n            }\n          }\n        }\n      }\n    }\n  }\n}\n"
       "N=auto, 16 at most" select n${depth}.json --keep
       /t/in/t/in/t/in/t/in/v --embedded-depth auto --promote /t/in/t/in/t/in/t/in=json
       --promote /t/in=yaml --promote /t/in/t/in/t/in=ini --promote /t/in/t/in=toml)
  endforeach()
  # Opened and left alone, all four are the texts they were.
  ed(0 "" "4 deep" patch 1.json ${chain} --embedded-depth auto --set /t/keep=x --out
     same.json)
  file(READ ${WORK}/1.json was)
  is(same.json "${was}")
endif()

# What is refused, and nothing is written.
ed(1 "" "patch: .*map.yaml:/data/bad.json" patch map.yaml --decode /data/bad.json=json
   --set /a=1 --out n.json)
ed(2 "" "map.yaml has no '/data/no'" patch map.yaml --decode /data/no=json --set /a=1
   --out n.json)
ed(2 "" "/data of map.yaml is a table, and only a text is opened" patch map.yaml
   --decode /data=json --set /a=1 --out n.json)
ed(2 "" "/data/app.json is named twice" patch map.yaml --decode /data/app.json=json
   --promote /data/app.json=json --set /a=1 --out n.json)
ed(2 "" "is 1 documents deep, and the embedded depth is 0" patch map.yaml --decode
   /data/app.json=json --embedded-depth 0 --set /a=1 --out n.json)
foreach(depth 17 x 1x -1 99999999999999999999)
  ed(2 "" "--embedded-depth takes a number up to 16, or auto" patch map.yaml
     --embedded-depth "${depth}" --set /a=1 --out n.json)
endforeach()
ed(1 "" "/data/log.toml: 1 value.s. or table.s. toml cannot hold" patch map.yaml
   --decode /data/log.toml=toml --set /data/log.toml/n=null --out n.json)
ed(2 "" "no codec|format 'nosuch'|nosuch" patch map.yaml --decode /data/app.json=nosuch
   --set /a=1 --out n.json)
ed(2 "" "codec: patch <file>" patch map.yaml --decode /data/app.json --set /a=1)
ed(2 "" "codec: patch <file>" patch map.yaml --set /a=1 --decode)
ed(2 "" "codec: format <file>" format map.yaml --decode /data/app.json=json)
# A document in a document: both are texts again, whichever is taken or moved.
file(WRITE ${WORK}/two.json
     "{\"o\": \"{\\\"i\\\":\\\"{\\\\\\\"p\\\\\\\":1}\\\",\\\"z\\\":3}\"}")
set(two --embedded-depth 2 --decode /o=json --decode /o/i=json)
ed(0 "" "2 embedded document" split two.json ${two} --part /o/i=in.json --rest
   out.json)
is(in.json "{\n  \"o\": \"{\\\"i\\\":\\\"{\\\\\\\"p\\\\\\\":1}\\\"}\"\n}\n")
ed(0 "{\n  \"o\": \"{\\\"i\\\":\\\"{\\\\\\\"p\\\\\\\":1}\\\",\\\"z\\\":3}\"\n}\n" "-"
   combine in.json out.json ${two} --to json)
file(WRITE ${WORK}/move.json "{\"a\": \"{\\\"p\\\":1}\", \"bb\": \"{\\\"q\\\":1}\"}")
ed(0
   "{\n  \"bb\": \"{\\\"q\\\":1,\\\"a\\\":\\\"{\\\\\\\"p\\\\\\\":2}\\\"}\"\n}\n"
   "-" patch move.json --decode /a=json --decode /bb=json --move /a=/bb/a --set
   /bb/a/p=2)

# What a word without quotes is counts as a change, and a line says what is lost with
# the text that is written anew.
file(WRITE ${WORK}/word.json "{\"o\": \"# note\\nport: 8080\\nv: '1'\\n\"}")
ed(0 "{\n  \"o\": \"port: \\\"8080\\\"\\nv: \\\"1\\\"\\n\"\n}\n"
   "yaml can hold comments, and no reader keeps them: any in /o" patch word.json
   --decode /o=yaml --set-text /o/port=8080)
ed(0 "{\n  \"o\": {\n    \"port\": \"8080\",\n    \"v\": \"1\"\n  }\n}\n"
   "any in /o are.*yaml carries no types, so its values are written to json" convert
   word.json --to json --promote /o=yaml)

# A copy has no value that was not named, nor one that a reader passed over, and no
# message has one.
file(WRITE ${WORK}/dup.json "{\"o\": \"{\\\"a\\\":\\\"hunter2\\\",\\\"a\\\":2}\"}")
ed(0 "{\n  \"o\": \"{\\\"a\\\":2}\"\n}\n" "-" select dup.json --decode /o=json --keep
   /o/a)
file(WRITE ${WORK}/tag.json "{\"o\": \"password: !hunter2\\n\"}")
file(WRITE ${WORK}/tag.yaml "password: !hunter2\n")
# libyaml and libfyaml give another line than the built-in parser.
ed(1 ""
   "tag.json:/o:[0-9]+:[0-9]+: this is no yaml; what is wrong with it is not shown"
   redact tag.json --mask /o/password --decode /o=yaml)
ed(1 "" "redact: tag.yaml:[0-9]+:[0-9]+: this is no yaml" redact tag.yaml --mask /password)

if(INI)
  # The table that the last value went from.
  file(WRITE ${WORK}/last.json "{\"o\": \"[s]\\na = 1\\n[t]\\nb = 2\\n\"}")
  ed(0 "{\n  \"o\": \"\\n[t]\\nb = 2\\n\"\n}\n"
     "s: nothing is left in this table, and ini has no empty one; left out" patch
     last.json --decode /o=ini --remove /o/s/a)
endif()
none(n.json)
is(map.yaml "${map}")
