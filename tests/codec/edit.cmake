# `configforge codec get`, `set` and `unset` (F-3i): one value of a document
# read, changed or removed, and every other byte as it was. It writes its own
# inputs.
#
#   -DCODEC=<the program>  -DWORK=<a directory of its own>
#   -DJSON, -DTOML, -DYAML, -DINI, -DCBOR, -DKDL=ON|OFF
#   -DYAML_OTHER=1 where libyaml or libfyaml reads YAML

cmake_minimum_required(VERSION 3.10)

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
endfunction()

# is(<file> <text>): the file is that text.
function(is name text)
  file(READ ${WORK}/${name} got)
  if(NOT got STREQUAL text)
    message(FATAL_ERROR "${name} is\n${got}\nand not\n${text}")
  endif()
endfunction()

if(TOML)
  set(top "# the server\n[server]\nport = 8080  # http\n")
  file(WRITE ${WORK}/a.toml "${top}host = 'web'\ntags = [1, 2]\n")
  ed(0 "8080\n" "^$" get a.toml server.port)
  ed(0 "2\n" "^$" get a.toml server.tags.1)
  ed(1 "" "key not found: server.nope" get a.toml server.nope)
  ed(1 "" "server is a table" get a.toml server)
  ed(1 "" "server.tags is an array" get a.toml server.tags)
  ed(0 "" "^$" set a.toml server.port 9090)
  string(REPLACE 8080 9090 top "${top}")
  is(a.toml "${top}host = 'web'\ntags = [1, 2]\n")
  # Text over text stays text, and --type says another.
  ed(0 "" "^$" set a.toml server.host 7)
  is(a.toml "${top}host = '7'\ntags = [1, 2]\n")
  ed(0 "" "^$" set a.toml server.host --type int 7)
  is(a.toml "${top}host = 7\ntags = [1, 2]\n")
  ed(0 "" "^$" set a.toml server.debug true)
  is(a.toml "${top}host = 7\ntags = [1, 2]\ndebug = true\n")
  ed(0 "" "^$" unset a.toml server.host)
  is(a.toml "${top}tags = [1, 2]\ndebug = true\n")
  ed(0 "" "^$" unset a.toml server.host)
  ed(1 "" "codec set: " set a.toml server.tags.5 3)
  ed(2 "" "'x' is not a value of type int" set a.toml server.port x --type int)
  ed(2 "" "no type 'nosuch'" set a.toml server.port x --type nosuch)
  ed(1 "" "codec set: " set a.toml server.port null)
  is(a.toml "${top}tags = [1, 2]\ndebug = true\n")
  # Standard output, another file, standard input.
  ed(0 "${top}tags = [1, 2]\n" "^$" unset a.toml server.debug --out -)
  is(a.toml "${top}tags = [1, 2]\ndebug = true\n")
  ed(0 "" "^$" set a.toml server.debug false --out b.toml)
  is(b.toml "${top}tags = [1, 2]\ndebug = false\n")
  is(a.toml "${top}tags = [1, 2]\ndebug = true\n")
  ed(2 "" "say --out" set - a 1 --as toml)
  # A value that looks like an option.
  ed(0 "" "^$" set a.toml -- arg --type)
  ed(0 "--type\n" "^$" get a.toml arg)
  # A document with an error in it is refused as it stands.
  file(WRITE ${WORK}/bad.toml "a = \nb = 1\n")
  ed(1 "" "bad.toml" set bad.toml b 2)
  is(bad.toml "a = \nb = 1\n")
  ed(1 "" "bad.toml" get bad.toml b)
endif()

if(JSON)
  file(WRITE ${WORK}/a.json "{\n  \"a\": {\"b\": 1.50, \"c\": null},\n  \"d\": \"x\"\n}\n")
  ed(0 "null\n" "^$" get a.json a.c)
  ed(0 "x\n" "^$" get a.json d)
  ed(0 "" "^$" set a.json a.c 2.5)
  is(a.json "{\n  \"a\": {\"b\": 1.50, \"c\": 2.5},\n  \"d\": \"x\"\n}\n")
  ed(0 "" "^$" unset a.json a.b)
  is(a.json "{\n  \"a\": {\"c\": 2.5},\n  \"d\": \"x\"\n}\n")
endif()

# YAML's editor is the built-in parser's.
if(YAML AND NOT YAML_OTHER)
  file(WRITE ${WORK}/a.yaml "a:\n  b: 1 # one\n  c: x\n")
  ed(0 "1\n" "^$" get a.yaml a.b)
  ed(0 "" "^$" set a.yaml a.b 2)
  ed(0 "" "^$" set a.yaml a.c 7)
  ed(0 "" "^$" set a.yaml a.d true)
  is(a.yaml "a:\n  b: 2 # one\n  c: \"7\"\n  d: true\n")
endif()

if(INI)
  file(WRITE ${WORK}/a.ini "# c\n[s]\nport = 80\n")
  ed(0 "80\n" "^$" get a.ini s.port)
  ed(0 "" "^$" set a.ini s.port 81)
  ed(0 "" "^$" set a.ini s.host web)
  is(a.ini "# c\n[s]\nport = 81\nhost = web\n")
endif()

if(CBOR AND JSON)
  ed(0 "" "-" convert a.json --to cbor --out a.cbor)
  ed(0 "" "^$" set a.cbor d longer)
  ed(0 "longer\n" "^$" get a.cbor d)
  ed(0 "2.5\n" "^$" get a.cbor a.c)
endif()

if(COMPRESS AND JSON AND EMIT)
  ed(0 "" "-" format a.json --out a.json.gz)
  ed(0 "" "^$" set a.json.gz d packed)
  ed(0 "packed\n" "^$" get a.json.gz d)
  ed(0 "gzip, then json (extension)\n" "-" detect a.json.gz)
endif()

# The comments cut, and a format that has none left as it is.
if(TOML)
  file(WRITE ${WORK}/c.toml "# top\na = 1 # one\nb = '# no'\n")
  ed(0 "a = 1\nb = '# no'\n" "^$" uncomment c.toml --out -)
  ed(0 "" "^$" uncomment c.toml)
  is(c.toml "a = 1\nb = '# no'\n")
endif()

# Of two values of one name the later is a configuration's, and is what is got.
if(JSON)
  file(WRITE ${WORK}/two.json "{\"a\": 1, \"b\": {\"x\": 1, \"x\": 2}, \"a\": 3}")
  ed(0 "3\n" "^$" get two.json a)
  ed(0 "2\n" "^$" get two.json b.x)
  # A later array takes the place of the one before it, with all its elements.
  file(WRITE ${WORK}/arrays.json "{\"a\": [1, 2, 3], \"a\": [9]}")
  ed(0 "9\n" "^$" get arrays.json a.0)
  ed(1 "" "key not found: a.2" get arrays.json a.2)
endif()
if(KDL)
  file(WRITE ${WORK}/two.kdl "a 1\na 2\nb x=1 x=2\n")
  ed(0 "2\n" "^$" get two.kdl a)
  ed(0 "2\n" "^$" get two.kdl b.x)
  # A name with a NUL in it, longer than the key that is asked for.
  string(REPEAT "x" 100000 long)
  file(WRITE ${WORK}/nul.kdl "\"a\\u{0}${long}\" 1\n")
  ed(1 "" "key not found: a" get nul.kdl a)
endif()

# A path as `query` prints it, and never a key made of its brackets.
if(YAML)
  set(list "services:\n  - port: 80 # a\n  - port: 81 # b\n")
  file(WRITE ${WORK}/list.yaml "${list}")
  ed(0 "81\n" "^$" get list.yaml "services[1].port")
endif()
if(YAML AND NOT YAML_OTHER)
  ed(0 "" "^$" set list.yaml "services[1].port" 82)
  string(REPLACE 81 82 list "${list}")
  is(list.yaml "${list}")
  ed(0 "" "^$" set list.yaml "\"services\"[0].\"port\"" 79)
  string(REPLACE 80 79 list "${list}")
  is(list.yaml "${list}")
  foreach(bad "services[x].port" "services[].port" "[0]" "services[1]port"
              "\"a.b\".c" "\"a" "a\"b")
    ed(2 "" "is no key" set list.yaml "${bad}" 1)
  endforeach()
  is(list.yaml "${list}")
  # A name that has them is the one that is there.
  file(WRITE ${WORK}/odd.yaml "\"a[0]\": 1\n")
  ed(0 "" "^$" set odd.yaml "a[0]" 2)
  is(odd.yaml "\"a[0]\": 2\n")
endif()

# A message that quotes a name shows what a terminal would obey.
if(TOML)
  file(WRITE ${WORK}/esc.toml "\"\\u001b[31m\" = 1\n\"\\u001b[31m\" = 2\n")
  ed(1 "" "x1b.31m' is already defined" get esc.toml a)
endif()

# The usage of each.
ed(2 "" "codec: uncomment <file>" uncomment)
ed(2 "" "codec: get <file> <key>" get)
ed(2 "" "codec: set <file> <key> <value>" set a b)
ed(2 "" "codec: unset <file> <key>" unset a b c)
ed(2 "" "codec: get <file> <key>" get a b --out c)
ed(2 "" "cannot read" get nosuch.json a)
