# Q-8: UPDATE of a document, its comments kept.
#
# Run with -DQUERY=<configforge-query> -DWORK=<a directory of its own> and
# -DYAML, -DTOML, -DJSON, -DINI, -DCBOR as built.
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")

# up(<exit> <stdout> <stderr regex> <arg>...)
function(up expected want_out want_err)
  execute_process(
    COMMAND "${QUERY}" ${ARGN}
    WORKING_DIRECTORY "${WORK}"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
  if(NOT "${rc}" STREQUAL "${expected}"
     OR NOT "${out}" STREQUAL "${want_out}"
     OR NOT "${err}" MATCHES "${want_err}")
    message(FATAL_ERROR "${ARGN}\nexpected exit ${expected}, '${want_err}' and\n"
                        "${want_out}\ngot ${rc}\n${out}${err}")
  endif()
endfunction()

function(is name text)
  file(READ "${WORK}/${name}" got)
  if(NOT got STREQUAL text)
    message(FATAL_ERROR "${name} is\n${got}\nand not\n${text}")
  endif()
endfunction()

# both(<file> <source> <stdout> <new text> <statement>): the dry run leaves the
# file, --write makes it the new text, and then nothing is left to change.
function(both name source want text sql)
  file(READ "${WORK}/${name}" was)
  up(1 "${want}" "^$" "${sql}" --source "${source}")
  is(${name} "${was}")
  up(0 "${want}" "^$" "${sql}" --source "${source}" --write)
  is(${name} "${text}")
  up(0 "" "^$" "${sql}" --source "${source}")
endfunction()

if(YAML)
  set(app "# services\nservices:\n  - name: web   # the front\n    port: 80\n"
          "    up: true\n    load: 1.5\n  - name: 'db'\n    port: 5432 # default\n"
          "    up: false\n    load: 2.5\n    extra: x\n\nname: \"app\" # last\n")
  string(CONCAT app ${app})
  file(WRITE "${WORK}/app.yaml" "${app}")
  string(REPLACE "port: 5432" "port: 5433" app "${app}")
  both(app.yaml "s=app.yaml#services" "services[1].port: 5432 -> 5433\n" "${app}"
       "UPDATE s SET port = 5433 WHERE name = 'db'")
  # Several columns of every row, a boolean by its word or by what `query` shows.
  string(REPLACE "up: true" "up: false" app "${app}")
  string(REPLACE "load: 1.5" "load: 3.0" app "${app}")
  string(REPLACE "load: 2.5" "load: 3.0" app "${app}")
  both(app.yaml "s=app.yaml#services"
       "services[0].up: true -> false\nservices[0].load: 1.5 -> 3.0\nservices[1].load: 2.5 -> 3.0\n"
       "${app}" "update s as t set up = 0, load = 3")
  # A text that reads as a number is written as a text.
  string(REPLACE "'db'" "\"82\"" app "${app}")
  both(app.yaml "s=app.yaml#services" "services[1].name: \"db\" -> \"82\"\n"
       "${app}" "UPDATE s SET name = '82' WHERE port > 5000")
  # The node view: any one value by its path.
  string(REPLACE "\"app\"" "\"it's\"" app "${app}")
  both(app.yaml "s=app.yaml" "name: \"app\" -> \"it's\"\n" "${app}"
       "UPDATE s SET value = 'it''s' WHERE path = 'name'")
  string(REPLACE "port: 80" "port: -1" app "${app}")
  both(app.yaml "s=app.yaml" "services[0].port: 80 -> -1\n" "${app}"
       "UPDATE s SET value = -1 WHERE path = 'services[0].port'")
  # Values made of the row's own, in every row another; one that is as it was is
  # not said.
  string(REPLACE "name: web " "name: \"WEB\" " app "${app}")
  string(REPLACE "port: -1" "port: 3" app "${app}")
  up(1 "services[0].name: \"web\" -> \"WEB\"\nservices[0].port: -1 -> 3\nservices[1].port: 5433 -> 2\n"
     "^$" "UPDATE s SET name = upper(name), port = length(name)" --source
     "s=app.yaml#services")
  up(0 "services[0].name: \"web\" -> \"WEB\"\nservices[0].port: -1 -> 3\n" "^$"
     "UPDATE s SET name = upper(name), port = length(name) WHERE name LIKE 'w%'"
     --source "s=app.yaml#services" --write)
  is(app.yaml "${app}")
  up(0 "services[1].name: \"82\" -> \"db-5433\"\n" "^$"
     "UPDATE s SET name = 'db-' || port WHERE port > 100" --source
     "s=app.yaml#services" --write)
  string(REPLACE "\"82\"" "\"db-5433\"" app "${app}")
  is(app.yaml "${app}")
  up(0 "name: \"it's\" -> \"my it's\"\n" "^$"
     "UPDATE s SET value = 'my ' || value WHERE path = 'name'" --source s=app.yaml
     --write)
  string(REPLACE "\"it's\"" "\"my it's\"" app "${app}")
  is(app.yaml "${app}")
  # No row is no change.
  up(0 "" "^$" "UPDATE s SET port = 1 WHERE name = 'no'" --source
     "s=app.yaml#services" --write)

  # Refused, all of it or nothing.
  foreach(
    case
    "s=app.yaml#services|UPDATE s SET extra = 'y'|'services\\[0\\]' has no 'extra'"
    "s=app.yaml#services|UPDATE s SET nope = 1|no such column 'nope'"
    "s=app.yaml#services|UPDATE s SET port = 1, PORT = 2|a column is set twice"
    "s=app.yaml#services|UPDATE s SET port = port|a number, a string"
    "s=app.yaml#services|UPDATE s SET port = upper(name)|is string, and the column 'port' is int"
    "s=app.yaml#services|UPDATE s SET name = upper(max(name))|an aggregate is not allowed here"
    "s=app.yaml#services|UPDATE s SET name = upper(nope)|no such column 'nope'"
    "s=app.yaml#services|UPDATE s SET name = (port = 1)|a number, a string"
    "s=app.yaml#services|UPDATE s SET port = 1 LIMIT 1|outside the portable subset"
    "s=app.yaml#services|UPDATE s SET s.port = 1|names a column alone"
    "s=app.yaml#services|UPDATE s port = 1|where SET is expected"
    "s=app.yaml#services|UPDATE source('app.yaml') SET value = 1|not source"
    "s=app.yaml#services|DELETE FROM s|UPDATE is the one statement"
    "s=app.yaml#services|INSERT INTO s VALUES (1)|UPDATE is the one statement"
    "s=app.yaml#services|DROP TABLE s|only reads"
    "s=app.yaml|UPDATE s SET path = 'x'|only `value` can be set"
    "s=app.yaml|UPDATE s SET value = 1 WHERE path = 'services'|has no value to set"
    "s=*.yaml#services|UPDATE s SET port = 1|a document in one file, or a table")
    string(REPLACE "|" ";" case "${case}")
    list(GET case 0 source)
    list(GET case 1 sql)
    list(GET case 2 why)
    up(2 "" "${why}" "${sql}" --source "${source}" --write)
    is(app.yaml "${app}")
  endforeach()
  up(2 "" "--write is for an UPDATE" "SELECT port FROM s" --source
     "s=app.yaml#services" --write)
  up(2 "" "are a SELECT's" "UPDATE s SET port = 1" --source
     "s=app.yaml#services" --format json)
  up(2 "" "one --source" "UPDATE s SET port = 1" --source
     "s=app.yaml#services,t=app.yaml")
  file(WRITE "${WORK}/dot.yaml" "\"a.b\": 1 # x\n")
  up(2 "" "a name that an edit cannot say" "UPDATE s SET value = 2 WHERE present = 1 AND type = 'int'" --source
     "s=dot.yaml" --write)
  is(dot.yaml "\"a.b\": 1 # x\n")
  # Columns that take a row's number's names.
  file(WRITE "${WORK}/row2.yaml"
       "r:\n  - {rowid: 7, oid: 8}\n  - {rowid: 9, oid: 1}\n")
  both(row2.yaml "s=row2.yaml#r" "r[1].oid: 1 -> 5\n"
       "r:\n  - {rowid: 7, oid: 8}\n  - {rowid: 9, oid: 5}\n"
       "UPDATE s SET oid = 5 WHERE rowid = 9")
endif()
if(TOML)
  file(WRITE "${WORK}/a.toml"
       "# top\n[[s]]\nn = 'a' # one\np = 1\n\n[[s]]\nn = 'b'\np = 0x10 # hex\n")
  both(a.toml "s=a.toml#s" "s[1].p: 16 -> 17\n"
       "# top\n[[s]]\nn = 'a' # one\np = 1\n\n[[s]]\nn = 'b'\np = 17 # hex\n"
       "UPDATE s SET p = 17 WHERE n = 'b'")
  up(2 "" "a.toml" "UPDATE s SET p = NULL" --source "s=a.toml#s" --write)
  # A date is no string, and a string does not take its place.
  file(WRITE "${WORK}/date.toml" "[[s]]\nd = 1979-05-27T07:32:00Z\nn = '1979-05-27'\n")
  up(2 "" "'s\\[0\\].d' is no string in the file" "UPDATE s SET d = 'soon'" --source
     "s=date.toml#s" --write)
  both(date.toml "s=date.toml#s" "s[0].n: \"1979-05-27\" -> \"1980-01-01\"\n"
       "[[s]]\nd = 1979-05-27T07:32:00Z\nn = '1980-01-01'\n"
       "UPDATE s SET n = '1980-01-01'")
endif()
if(JSON)
  file(WRITE "${WORK}/a.json" "{ \"s\": { \"x\": {\"v\":1}, \"y\": {\"v\": 2} } }\n")
  both(a.json "s=a.json#s" "s.y.v: 2 -> null\n"
       "{ \"s\": { \"x\": {\"v\":1}, \"y\": {\"v\": null} } }\n"
       "UPDATE s SET v = NULL WHERE v = 2")
  file(WRITE "${WORK}/a.json5" "// c\n{ s: [ {v: 1,}, /* d */ {v: 2} ] }\n")
  both(a.json5 "s=a.json5#s" "s[0].v: 1 -> 7\n"
       "// c\n{ s: [ {v: 7,}, /* d */ {v: 2} ] }\n" "UPDATE s SET v = 7 WHERE v = 1")
  # A null takes its column's type.
  file(WRITE "${WORK}/null.json"
       "{\"s\": [{\"v\": 1.5, \"b\": true}, {\"v\": null, \"b\": null}]}\n")
  both(null.json "s=null.json#s"
       "s[0].v: 1.5 -> 3.0\ns[0].b: true -> false\ns[1].v: null -> 3.0\ns[1].b: null -> false\n"
       "{\"s\": [{\"v\": 3.0, \"b\": false}, {\"v\": 3.0, \"b\": false}]}\n"
       "UPDATE s SET v = 3, b = 0")
  # A column has one type; the node view sets what it is told.
  up(2 "" "'s\\[0\\].v' is string, and the column 'v' is int"
     "UPDATE s SET v = 'q' WHERE v = 7" --source "s=a.json5#s" --write)
  both(a.json5 "s=a.json5" "s[0].v: 7 -> \"q\"\n"
       "// c\n{ s: [ {v: \"q\",}, /* d */ {v: 2} ] }\n"
       "UPDATE s SET value = 'q' WHERE path = 's[0].v'")
  # The run's time holds for the changes too, and the file is as it was.
  string(REPEAT "{\"a\": 1}," 9000 many)
  file(WRITE "${WORK}/many.json" "{\"s\": [${many} {\"a\": 2}]}\n")
  file(READ "${WORK}/many.json" was)
  up(2 "" "ran past 700 ms" "UPDATE s SET a = 3" --source "s=many.json#s" --write
     --timeout-ms 700)
  is(many.json "${was}")
endif()
# Rows that a table has in several places.
if(TOML)
  file(WRITE "${WORK}/apart.toml"
       "[s.a]\nn = 1\n[t]\nz = 1\n[s.b]\nn = 2 # b\n[t.u.v]\nn = 5\n[s.a.x]\ny = 1\n[s.c]\nn = 3\n")
  both(apart.toml "s=apart.toml#s" "s.b.n: 2 -> 9\ns.c.n: 3 -> 9\n"
       "[s.a]\nn = 1\n[t]\nz = 1\n[s.b]\nn = 9 # b\n[t.u.v]\nn = 5\n[s.a.x]\ny = 1\n[s.c]\nn = 9\n"
       "UPDATE s SET n = 9 WHERE n > 1")
endif()
if(INI)
  file(WRITE "${WORK}/a.ini" "; c\n[web]\nport = 80\n[db]\nport = 5432 ; d\n")
  file(READ "${WORK}/a.ini" ini)
  string(REPLACE "= 80" "= 81" ini "${ini}")
  both(a.ini "s=a.ini" "web.port: 80 -> 81\n" "${ini}"
       "UPDATE s SET value = 81 WHERE path = 'web.port'")
  file(WRITE "${WORK}/b.ini" "[s.a]\non = true\nn = db\n[s.b]\non = false\nn = web\n")
  both(b.ini "s=b.ini#s" "s.b.on: false -> true\ns.b.n: \"web\" -> \"7 z\"\n"
       "[s.a]\non = true\nn = db\n[s.b]\non = true\nn = \"7 z\"\n"
       "UPDATE s SET \"on\" = TRUE, n = '7 z' WHERE n = 'web'")
  # A text that the file could only give back as something else.
  file(WRITE "${WORK}/t.ini" "[s.a]\nn = alpha\n[s.b]\nn = beta\n")
  foreach(text 5 true 1.5)
    up(2 "" "'s.a.n' would read back as" "UPDATE s SET n = '${text}' WHERE n = 'alpha'"
       --source "s=t.ini#s" --write)
  endforeach()
  up(2 "" "'s.a.n' would read back as int" "UPDATE s SET value = '5' WHERE path = 's.a.n'"
     --source "s=t.ini")
  is(t.ini "[s.a]\nn = alpha\n[s.b]\nn = beta\n")
  up(2 "" "ini has no null" "UPDATE s SET value = NULL WHERE path = 'web.port'"
     --source "s=a.ini")
endif()
