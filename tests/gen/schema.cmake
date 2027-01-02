# `configforge gen schema --from`: a contract drafted from a sample file
# (D-96). Run with -DGEN=<configforge-gen> -DWORK=<a directory of its own>,
# and -DTOML=ON|OFF -DINI=ON|OFF for the formats this build has: a case
# that needs a format the build left out is not run. -DMEMBERS=ON|OFF is
# CF_WITH_MEMBERS, without which an array of tables is left out. UNIT_SCHEMA names
# the generator's unit-bearing contract fixture.

file(REMOVE_RECURSE ${WORK})
file(MAKE_DIRECTORY ${WORK})

# Runs configforge-gen in WORK and leaves its standard output in sc_out and
# its standard error in sc_err. The exit code is checked as well as the
# text: a tool that printed nothing would pass a check on the text alone.
function(sc_run name expect)
  execute_process(
    COMMAND ${GEN} ${ARGN}
    WORKING_DIRECTORY ${WORK}
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
  if(NOT rc EQUAL expect)
    message(FATAL_ERROR "${name}: expected exit ${expect}, got ${rc}\n${err}")
  endif()
  set(sc_out
      "${out}"
      PARENT_SCOPE)
  set(sc_err
      "${err}"
      PARENT_SCOPE)
endfunction()

# Assert that output from the generator matches a regular expression.
function(
  sc_has
  name
  what
  text
  regex)
  if(NOT "${text}" MATCHES "${regex}")
    message(FATAL_ERROR "${name}: ${what} lacks '${regex}':\n${text}")
  endif()
endfunction()

# Assert that output from the generator has no match for the expression.
function(
  sc_lacks
  name
  what
  text
  regex)
  if("${text}" MATCHES "${regex}")
    message(FATAL_ERROR "${name}: ${what} holds '${regex}':\n${text}")
  endif()
endfunction()

# One name that is a value and a table, and a name that is no key's, each refused by it.
file(WRITE ${WORK}/both.json "{\"a\": 1, \"a\": {\"b\": 2}}")
sc_run(both 2 schema --from both.json)
sc_has(both "stderr" "${sc_err}" "key 'a' is both a value and a container")
file(WRITE ${WORK}/name.json "{\"a b\": {}}")
sc_run(name 2 schema --from name.json)
sc_has(name "stderr" "${sc_err}" "'a b' is no name of a key")

if(TOML)
  file(WRITE ${WORK}/sample.toml
       "debug = true\nratio = 0.5\ntags = [\"a\", \"b\"]\n"
       "[server]\nport = 8080\nhost = \"web\"\n")

  # toml: every value a key, its type from the value, nothing else.
  sc_run(
    toml
    0
    schema
    --from
    sample.toml
    --out
    s.json)
  file(READ ${WORK}/s.json schema)
  sc_has(toml "the schema" "${schema}"
         "\"port\": \\{ \"type\": \"integer\", \"description\": \"\" \\}")
  sc_has(toml "the schema" "${schema}"
         "\"host\": \\{ \"type\": \"string\", \"description\": \"\" \\}")
  sc_has(toml "the schema" "${schema}" "\"boolean\"")
  sc_has(toml "the schema" "${schema}" "\"number\"")
  sc_has(toml "the schema" "${schema}" "\"array\"")
  sc_has(toml "the schema" "${schema}" "\"title\": \"sample\"")
  sc_lacks(toml "the schema" "${schema}" "\"default\"")
  sc_lacks(toml "the schema" "${schema}" "\"required\"")
  sc_has(toml "stderr" "${sc_err}" "a draft from sample.toml: 5 key\\(s\\)")

  # holds: the sample holds to its own draft, and a misspelt key does not.
  sc_run(
    holds
    0
    check
    --schema
    s.json
    sample.toml)
  file(WRITE ${WORK}/typo.toml "[server]\nprot = 1\n")
  sc_run(
    typo
    1
    check
    --schema
    s.json
    typo.toml)

  # gen: the draft is a contract the C writer can write.
  sc_run(
    gen
    0
    --schema
    s.json
    --out
    s.c)

  # Standard output, a custom title, and a format for an unnamed input.
  sc_run(
    stdout
    0
    schema
    --from
    sample.toml
    --title
    mine)
  sc_has(stdout "standard output" "${sc_out}" "\"title\": \"mine\"")
  execute_process(
    COMMAND ${GEN} schema --from - --as toml
    WORKING_DIRECTORY ${WORK}
    INPUT_FILE ${WORK}/sample.toml
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "stdin: expected exit 0, got ${rc}\n${err}")
  endif()
  sc_has(stdin "standard output" "${out}" "\"title\": \"stdin\"")
  sc_has(stdin "stderr" "${err}" "a draft from -: 5 key\\(s\\)")
endif()

if(INI)
  # ini: text with no types, typed by what it says (D-24).
  file(WRITE ${WORK}/sample.ini "[server]\nport = 8080\nname = web\n")
  sc_run(
    ini
    0
    schema
    --from
    sample.ini)
  sc_has(ini "the schema" "${sc_out}" "\"port\": \\{ \"type\": \"integer\"")
  sc_has(ini "the schema" "${sc_out}" "\"name\": \\{ \"type\": \"string\"")
endif()

# left_out: what a contract has no type for is named, and the rest drafted.
file(WRITE ${WORK}/odd.json
     "{\"n\": null, \"rows\": [{\"a\": 1}, 2], \"mix\": [1, \"a\"],"
     " \"none\": [], \"k\": 1}")
sc_run(
  left_out
  0
  schema
  --from
  odd.json
  --out
  odd.schema.json)
foreach(
  line
  "n: a null, whose type the sample does not show; left out"
  "rows: an array of mixed types, which a contract has no type for; left out"
  "mix: an array of mixed types, which a contract has no type for; left out"
  "none: an empty array, whose element type the sample does not show; left out"
  "a draft from odd.json: 1 key\\(s\\)")
  sc_has(left_out "stderr" "${sc_err}" "${line}")
endforeach()
file(READ ${WORK}/odd.schema.json odd)
sc_has(left_out "the schema" "${odd}" "\"k\"")
foreach(key n rows mix none)
  sc_lacks(left_out "the schema" "${odd}" "\"${key}\":")
endforeach()

# tables: an array of tables is drafted by the members of all of them (D-280).
file(
  WRITE ${WORK}/tables.json
  "{\"up\": [{\"host\": \"a\", \"tls\": {\"on\": true}, \"tags\": [], \"none\": null,"
  " \"to\": [{\"port\": 1}]},"
  " {\"host\": \"b\", \"weight\": 2, \"tags\": [\"x\"], \"none\": null,"
  " \"to\": [{\"port\": 2, \"name\": \"n\"}, {}]}], \"k\": 1}")
file(
  WRITE ${WORK}/two.json
  "{\"s\": [{\"n\": 1, \"m\": 1, \"v\": 1, \"z\": null, \"0\": 1, \"l\": [1], \"e\": []},"
  " {\"n\": 1.5, \"m\": \"x\", \"v\": {\"k\": 1}, \"z\": \"t\", \"l\": 1,"
  " \"e\": [{\"q\": true}]}], \"em\": [{}, {}], \"a\": [[{\"b\": 1}]], \"s2.0\": [{\"a\": 1}]}"
)
sc_run(tables 0 schema --from tables.json --out tables.schema.json)
file(READ ${WORK}/tables.schema.json schema)
if(MEMBERS)
  string(REGEX REPLACE "[ \n]" "" schema "${schema}")
  foreach(
    member
    "\"up\":{\"type\":\"array\",\"items\":{\"type\":\"object\""
    "\"host\":{\"type\":\"string\""
    "\"weight\":{\"type\":\"integer\""
    "\"tags\":{\"type\":\"array\",\"description\":\"\",\"items\":{\"type\":\"string\"}"
    "\"tls\":{\"type\":\"object\",\"properties\":{\"on\":{\"type\":\"boolean\""
    "\"to\":{\"type\":\"array\",\"items\":{\"type\":\"object\""
    "\"port\":{\"type\":\"integer\""
    "\"name\":{\"type\":\"string\"")
    string(FIND "${schema}" "${member}" at)
    if(at EQUAL -1)
      message(FATAL_ERROR "tables: the schema lacks ${member}:\n${schema}")
    endif()
  endforeach()
  sc_lacks(tables "the schema" "${schema}" "required|\"none\"")
  sc_has(tables "stderr" "${sc_err}" "gen schema: up\\.\\*\\.none: a null, whose")
  sc_has(tables "stderr" "${sc_err}" "a draft from tables.json: 7 key\\(s\\)")

  # The sample without its null holds to the draft; a misspelt member does not.
  file(READ ${WORK}/tables.json sample)
  string(REPLACE "\"none\": null, " "" sample "${sample}")
  string(REPLACE " \"none\": null," "" sample "${sample}")
  file(WRITE ${WORK}/holds.json "${sample}")
  sc_run(tables_hold 0 check --schema tables.schema.json holds.json)
  string(REPLACE "weight" "wieght" sample "${sample}")
  file(WRITE ${WORK}/typo.json "${sample}")
  sc_run(tables_typo 1 check --schema tables.schema.json typo.json)
  sc_has(tables_typo "stderr" "${sc_err}${sc_out}" "up\\.1\\.wieght")

  # two: what the tables do not agree on, and what has no type.
  sc_run(two 0 schema --from two.json --out two.schema.json)
  foreach(
    line
    "s\\.\\*\\.n: an integer in one table of the array and a real in another; a real,"
    "s\\.\\*\\.m: the tables of the array have it as two types; left out"
    "s\\.\\*\\.v: the tables of the array have it as two types; left out"
    "s\\.\\*\\.l: the tables of the array have it as two types; left out"
    "s\\.\\*\\.0: a name that is a number is an index in the contract"
    "s2\\.0\\.\\*\\.a: a name that is a number is an index in the contract"
    "em: an array of tables with no member that has a type; left out"
    "a: an array of arrays, which a contract has no type for; left out"
    "a draft from two.json: 3 key\\(s\\)")
    sc_has(two "stderr" "${sc_err}" "${line}")
  endforeach()
  sc_lacks(two "stderr" "${sc_err}" "\\.v\\.k|\\.z:|\\.e:|\\.b:")
  file(READ ${WORK}/two.schema.json schema)
  foreach(member "\"n\": . \"type\": \"number\"" "\"z\": . \"type\": \"string\""
                 "\"q\": . \"type\": \"boolean\"")
    sc_has(two "the schema" "${schema}" "${member}")
  endforeach()
  if(TOML)
    file(WRITE ${WORK}/tables.toml
         "[[up]]\nhost = \"a\"\n[[up]]\nhost = \"b\"\nport = 1\n")
    sc_run(tables_toml 0 schema --from tables.toml --out tables.schema.json)
    sc_has(tables_toml "stderr" "${sc_err}" "a draft from tables.toml: 2 key")
    sc_run(tables_toml_hold 0 check --schema tables.schema.json tables.toml)
  endif()
else()
  sc_has(
    tables "stderr" "${sc_err}"
    "up: an array of tables, and this build was compiled without CF_WITH_MEMBERS;"
  )
  sc_has(tables "stderr" "${sc_err}" "a draft from tables.json: 1 key\\(s\\)")
endif()

# Unusable input, each exit 2.
sc_run(no_from 2 schema)
sc_run(
  missing
  2
  schema
  --from
  missing.toml)
sc_has(missing "stderr" "${sc_err}" "gen: cannot read missing.toml")
sc_run(
  no_format
  2
  schema
  --from
  odd.json
  --as
  nosuch)
sc_has(no_format "stderr" "${sc_err}" "no format called 'nosuch'")

# Built-in units are part of the contract, including integer list items.
sc_run(
  units_json
  0
  --schema
  "${UNIT_SCHEMA}"
  --lang
  contract-json)
sc_has(units_json "definitions" "${sc_out}"
       "\"key\": \"timeout\",[^}]*\"unit\": \"duration\"")
sc_has(units_json "definitions" "${sc_out}"
       "\"key\": \"limit\",[^}]*\"unit\": \"size\"")
sc_has(units_json "definitions" "${sc_out}"
       "\"key\": \"retries\",[^}]*\"unit\": null")
sc_has(units_json "definitions" "${sc_out}"
       "\"key\": \"delays\",[^}]*\"unit\": \"duration\"")

sc_run(
  units_c
  0
  --schema
  "${UNIT_SCHEMA}"
  --lang
  c)
sc_has(units_c "the generated definition" "${sc_out}"
       "d\\.unit = cf_unit_duration_get\\(\\);")
sc_has(units_c "the generated definition" "${sc_out}"
       "d\\.unit = cf_unit_size_get\\(\\);")
sc_run(
  units_cpp
  0
  --schema
  "${UNIT_SCHEMA}"
  --lang
  cpp)
sc_has(units_cpp "the generated keys" "${sc_out}" "/\\* duration \\*/")
sc_has(units_cpp "the generated keys" "${sc_out}" "/\\* size \\*/")
sc_run(
  units_rust
  0
  --schema
  "${UNIT_SCHEMA}"
  --lang
  rust)
sc_has(units_rust "the generated keys" "${sc_out}" "// duration")
sc_has(units_rust "the generated keys" "${sc_out}" "// size")
sc_run(
  units_python
  0
  --schema
  "${UNIT_SCHEMA}"
  --lang
  python)
sc_has(units_python "the generated keys" "${sc_out}" "# duration")
sc_has(units_python "the generated keys" "${sc_out}" "# size")

file(WRITE "${WORK}/unknown-unit.json"
     "{\"properties\":{\"n\":{\"type\":\"integer\",\"x-unit\":\"other\"}}}")
sc_run(unknown_unit 2 --schema unknown-unit.json)
sc_has(unknown_unit "stderr" "${sc_err}" "an x-unit names a known unit")
file(WRITE "${WORK}/unit-on-string.json"
     "{\"properties\":{\"n\":{\"type\":\"string\",\"x-unit\":\"duration\"}}}")
sc_run(unit_on_string 2 --schema unit-on-string.json)
sc_has(unit_on_string "stderr" "${sc_err}"
       "x-unit.*is a JSON Schema keyword this library does not read")

# `_` alone is a key, and no name of a field in Rust.
file(WRITE ${WORK}/lone.json "{\"properties\":{\"_\":{\"type\":\"integer\"}}}")
sc_run(lone 0 --schema lone.json --lang rust)
sc_has(lone "output" "${sc_out}" "pub k_: i64 = \"_\" => 0")

# Two lists of tables, or a list and a field, that are one name in C++ (D-278).
if(MEMBERS)
  set(of_x "{\"type\":\"array\",\"items\":{\"type\":\"object\",\"properties\":")
  set(of_x "${of_x}{\"x\":{\"type\":\"integer\"}}}}")
  file(WRITE ${WORK}/types.json "{\"properties\":{\"a.b\":${of_x},\"a_b\":${of_x}}}")
  sc_run(types 2 --schema types.json --lang cpp)
  sc_has(types "stderr" "${sc_err}" "'a.b' and 'a_b' are both 'AB' in cpp")
  file(
    WRITE ${WORK}/fields.json
    "{\"properties\":{\"l.a-b\":{\"type\":\"integer\"},\"l.a_b\":${of_x}}}")
  sc_run(fields 2 --schema fields.json --lang cpp)
  sc_has(fields "stderr" "${sc_err}" "'l.a-b' and 'l.a_b' are both 'a_b' in cpp")
  foreach(lang IN ITEMS rust python)
    sc_run(types_${lang} 2 --schema types.json --lang ${lang})
    sc_has(types_${lang} "stderr" "${sc_err}" "'a.b' and 'a_b' are both '")
    sc_run(fields_${lang} 2 --schema fields.json --lang ${lang})
    sc_has(fields_${lang} "stderr" "${sc_err}" "'l.a-b' and 'l.a_b' are both '")
  endforeach()
endif()

# A shell command is one string, however long.
# cmake-lint: disable=C0301
# `--out`, for both writers (D-127): the file is replaced whole or not at
# all, its schema may be the file, and what is not a regular file is written
# through.
set(out_schema
    [[{"type":"object","additionalProperties":false,"properties":{"a.b":{"type":"integer","default":1}}}]]
)
file(WRITE ${WORK}/s.json "${out_schema}")
file(WRITE ${WORK}/sample.json "{\"x\":1}\n")
sc_run(
  to_file
  0
  --schema
  s.json
  --lang
  python
  --out
  mod.py)
file(READ ${WORK}/mod.py want)
file(WRITE ${WORK}/self.json "${out_schema}")
sc_run(
  to_schema
  0
  --schema
  self.json
  --lang
  python
  --out
  self.json)
file(READ ${WORK}/self.json got)
string(REPLACE "self.json" "s.json" got "${got}")
if(NOT got STREQUAL want)
  message(
    FATAL_ERROR
      "--out naming the schema: the schema was cut before it was read:\n${got}")
endif()

# A run that fails leaves what was there: two keys that are one C++ name.
file(
  WRITE ${WORK}/clash.json
  [[{"type":"object","additionalProperties":false,"properties":{"a.b":{"type":"integer"},"a_b":{"type":"integer"}}}]]
)
file(WRITE ${WORK}/kept.hpp "kept\n")
sc_run(
  failed
  2
  --schema
  clash.json
  --lang
  cpp
  --out
  kept.hpp)
if(NOT EXISTS ${WORK}/kept.hpp)
  message(FATAL_ERROR "a failed gen removed the file at --out")
endif()
file(READ ${WORK}/kept.hpp got)
if(NOT got STREQUAL "kept\n")
  message(FATAL_ERROR "a failed gen changed the file at --out:\n${got}")
endif()

# sh(<name> <script>): the script in WORK, the program as $1; exit 0.
function(sh name script)
  execute_process(
    COMMAND sh -c "${script}" sh "${GEN}"
    WORKING_DIRECTORY ${WORK}
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
  if(NOT rc STREQUAL "0")
    message(FATAL_ERROR "${name}: exit ${rc}\n${out}\n${err}")
  endif()
endfunction()

if(CMAKE_HOST_UNIX)
  sh("a full file system keeps the files"
     "cp sample.json kept.json && printf old > old.py &&
     ( trap '' XFSZ; ulimit -f 0;
       \"$1\" --schema s.json --lang python --out old.py; test $? = 2 ) &&
     ( trap '' XFSZ; ulimit -f 0;
       \"$1\" schema --from sample.json --out kept.json; test $? = 2 ) &&
     test \"$(cat old.py)\" = old && cmp sample.json kept.json && ! ls -a | grep cf-tmp"
  )
  sh("a symbolic link as --out"
     "printf old > real.py && ln -s real.py link.py &&
     \"$1\" --schema s.json --lang python --out link.py && test -h link.py &&
     cmp real.py mod.py &&
     \"$1\" schema --from sample.json --out link.py && test -h link.py && grep -q schema real.py"
  )
  sh("a failed gen keeps a link and a FIFO"
     "ln -s /dev/null null.hpp && mkfifo fifo &&
     { \"$1\" --schema clash.json --lang cpp --out null.hpp; test $? = 2; } &&
     { \"$1\" --schema clash.json --lang cpp --out fifo; test $? = 2; } &&
     test -h null.hpp && test -p fifo")
  sh("a FIFO, /dev/null and /dev/stdout as --out"
     "{ cat fifo > read.py & } &&
     \"$1\" --schema s.json --lang python --out fifo && wait && test -p fifo &&
     cmp read.py mod.py &&
     \"$1\" --schema s.json --lang python --out /dev/null && test -c /dev/null &&
     \"$1\" --schema s.json --lang python --out /dev/stdout | cmp - mod.py &&
     \"$1\" --schema s.json --lang python --out /dev/stdout > read.py && cmp read.py mod.py"
  )
  file(REMOVE ${WORK}/fifo ${WORK}/link.py ${WORK}/null.hpp)
endif()

# Standard output that takes nothing is exit 2, for every command that
# prints; standard input that cannot be read drafts nothing.
if(CMAKE_HOST_UNIX AND EXISTS "/dev/full")
  foreach(
    lang
    c
    cpp
    rust
    python
    contract-json
    bash
    zsh
    fish
    powershell
    man
    sample-toml
    sample-yaml)
    sh("${lang} > /dev/full"
       "\"$1\" --schema s.json --lang ${lang} > /dev/full 2> said; test $? = 2 && grep -q 'standard output' said"
    )
  endforeach()
  foreach(args "schema --from sample.json" "check --schema s.json sample.json"
               "--version")
    if(args MATCHES "^check")
      file(WRITE ${WORK}/sample.json "{\"a\":{\"b\":1}}\n")
    endif()
    sh("${args} > /dev/full"
       "\"$1\" ${args} > /dev/full 2> said; test $? = 2 && grep -q 'standard output' said"
    )
  endforeach()
endif()
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
  sh("schema --from a directory on standard input"
     "\"$1\" schema --from - --as json < . > printed; test $? = 2 && test ! -s printed"
  )
  sh("schema --from no standard input"
     "\"$1\" schema --from - --as json <&- > printed; test $? = 2 && test ! -s printed"
  )
endif()

# A name the generated language keeps for itself is no --name, and an option
# given twice is refused rather than one of the two dropped.
file(WRITE ${WORK}/n.json "{\"type\":\"object\",\"properties\":{}}\n")
foreach(
  name
  int
  for
  default
  void
  main
  linux
  errno
  offsetof
  va_start)
  sc_run(
    "--name ${name} for C"
    2
    --schema
    n.json
    --name
    ${name})
endforeach()
foreach(
  name
  cf
  default
  class
  int
  linux
  errno
  cf_i64)
  sc_run(
    "--name ${name} for C++"
    2
    --schema
    n.json
    --lang
    cpp
    --name
    ${name})
endforeach()
sc_run(
  "--name class for C"
  0
  --schema
  n.json
  --name
  class)
foreach(
  name
  keys
  bind
  define
  Contract
  restrict)
  sc_run(
    "--name ${name} for C++"
    0
    --schema
    n.json
    --lang
    cpp
    --name
    ${name})
endforeach()
foreach(option "--schema;n.json" "--lang;c" "--name;x" "--out;o.c")
  sc_run(
    "${option} twice"
    2
    --schema
    n.json
    --lang
    c
    --name
    x
    --out
    o.c
    ${option})
  if(EXISTS ${WORK}/o.c)
    message(FATAL_ERROR "${option} twice: a file was written")
  endif()
endforeach()
file(
  WRITE ${WORK}/order.json
  "{\"a\":{\"x\":1},\"ab\":1,\"a_\":1,\"a-b-c\":{\"y\":1},\"a-b\":1,\"a-a\":{\"z\":1},"
  "\"p\":{\"q\":{\"x\":1},\"q-r\":2}}\n")
foreach(option "--from;order.json" "--title;t" "--out;o.json")
  sc_run(
    "schema ${option} twice"
    2
    schema
    --from
    order.json
    --title
    t
    --out
    o.json
    ${option})
endforeach()

# A level's properties are in byte order of their names, where a name sorts
# before the longer ones it starts, whatever is nested under it.
sc_run(
  "order"
  0
  schema
  --from
  order.json)
string(REGEX MATCHALL "\"[^\"]+\": {" got "${sc_out}")
string(REGEX REPLACE "\"properties\": {;?" "" got "${got}")
string(REGEX REPLACE "[\": {]" "" got "${got}")
string(REGEX REPLACE ";+" " " got "${got}")
string(STRIP "${got}" got)
if(NOT got STREQUAL "a x a-a z a-b a-b-c y a_ ab p q x q-r")
  message(FATAL_ERROR "order: ${got}\n${sc_out}")
endif()

# The time both writers take grows with the number of keys, not its square.
# cmake-lint does not know the one-number form of RANGE.
# cmake-lint: disable=E1120
set(keys "")
foreach(i RANGE 199)
  set(block "")
  foreach(j RANGE 199)
    string(APPEND block "\"k${i}-${j}\":1,")
  endforeach()
  string(APPEND keys "${block}\"t${i}\":{\"v\":1},")
endforeach()
file(WRITE ${WORK}/many.json "{${keys}\"z\":1}\n")
foreach(args "schema;--from;many.json;--out;many.schema.json"
             "--schema;many.schema.json;--lang;cpp;--out;many.hpp")
  execute_process(
    COMMAND ${GEN} ${args}
    WORKING_DIRECTORY ${WORK}
    RESULT_VARIABLE rc
    ERROR_VARIABLE err
    TIMEOUT 60)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "many keys, ${args}: ${rc}\n${err}")
  endif()
endforeach()
