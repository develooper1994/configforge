# Q-13 (D-325): UPDATE of a table in a SQLite database.
#
# Run with -DQUERY=<configforge-query> -DMAKE_DB=<query_make_db> and
# -DWORK=<a directory of its own>.
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
execute_process(COMMAND "${MAKE_DB}" "${CMAKE_CURRENT_LIST_DIR}/data/update.sql"
                        "${WORK}/a.db" RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "the database was not made")
endif()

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

# both(<table> <stdout> <stderr regex> <select> <csv> <statement>): the dry run
# leaves the file, --write changes it, the rows then read as they should, and
# nothing is left to change.
function(both table want note select rows sql)
  file(SHA256 "${WORK}/a.db" was)
  up(1 "${want}" "${note}" "${sql}" --source "t=sqlite:a.db/${table}")
  file(SHA256 "${WORK}/a.db" now)
  if(NOT was STREQUAL now)
    message(FATAL_ERROR "${sql}: a run without --write changed the file")
  endif()
  up(0 "${want}" "${note}" "${sql}" --source "t=sqlite:a.db/${table}" --write)
  up(0 "${rows}" "^$" "${select}" --source "t=sqlite:a.db/${table}" --format csv)
  up(0 "" "^$" "${sql}" --source "t=sqlite:a.db/${table}" --write)
endfunction()

both(services "t[2].port: 5432 -> 5433\n" "^$" "SELECT id, port FROM t ORDER BY id"
     "id,port\n1,80\n2,5433\n7,\n" "UPDATE t SET port = 5433 WHERE name = 'db'")
# Every kind of value, and only what is another is said.
both(services
     "t[1].load: 0.5 -> 3.0\nt[1].note: \"front\" -> \"it's\"\nt[1].raw: x'00ff' -> null\nt[2].load: 2.5 -> 3.0\nt[2].note: null -> \"it's\"\n"
     "^$"
     "SELECT id, load, note, raw FROM t ORDER BY id"
     "id,load,note,raw\n1,3.0,it's,\n2,3.0,it's,\n7,,3,x''\n"
     "UPDATE t SET load = 3, note = 'it''s', raw = NULL WHERE port IS NOT NULL")
both(services "t[7].note: 3 -> \"3\"\n" "^$"
     "SELECT note FROM t WHERE note = '3'" "note\n3\n"
     "UPDATE t SET note = '3' WHERE id = 7")
both(services "t[2].size: 2.25 -> 4\n" "^$" "SELECT size FROM t WHERE id = 2"
     "size\n4\n" "UPDATE t SET size = 4.0 WHERE id = 2")
# Values made of the row's own, one that is NULL too.
up(1 "t[1].name: \"web\" -> \"web-80\"\nt[1].port: 80 -> 3\nt[2].name: \"db\" -> \"db-5433\"\nt[2].port: 5433 -> 2\n"
   "^$" "UPDATE t SET name = name || '-' || port, port = length(name) WHERE id < 7" --source
   "t=sqlite:a.db/services")
up(0 "t[1].note: \"it's\" -> \"IT'S\"\nt[2].note: \"it's\" -> \"IT'S\"\n" "^$"
   "UPDATE t SET note = upper(note) WHERE id < 7" --source "t=sqlite:a.db/services"
   --write)
up(0 "t[1].note: \"IT'S\" -> \"web80\"\nt[2].note: \"IT'S\" -> \"db5433\"\nt[7].note: \"3\" -> null\n"
   "^$" "UPDATE t SET note = name || port" --source "t=sqlite:a.db/services" --write)
up(0 "note\nweb80\ndb5433\n\n" "^$" "SELECT note FROM t ORDER BY id" --source
   "t=sqlite:a.db/services" --format csv)
# A key of two columns, and no number to a row.
both(pairs "t[1, \"y\"].v: \"two\" -> \"2\"\n" "^$" "SELECT b, a, v FROM t ORDER BY b, a"
     "b,a,v\n1,x,one\n1,y,2\n2,x,three\n"
     "UPDATE t SET v = '2' WHERE a = 'y'")
# The key itself, from what it was.
both(pairs "t[2, \"x\"].b: 2 -> 3\n" "^$" "SELECT b FROM t WHERE v = 'three'"
     "b\n3\n" "UPDATE t SET b = 3 WHERE v = 'three'")
# Two rows alike are two.
both(plain "t[1].oid: 1 -> 5\nt[2].oid: 1 -> 5\n" "^$" "SELECT rowid, oid FROM t"
     "rowid,oid\nsame,5\nsame,5\nother,2\n"
     "UPDATE t SET oid = 5 WHERE rowid = 'same'")
both(watched "t[3].v: 30 -> 31\n" "t has 1 trigger" "SELECT v FROM t WHERE id = 3"
     "v\n31\n" "UPDATE t SET v = 31 WHERE id = 3")
up(0 "n\n1\n" "^$" "SELECT n FROM log" --source "sqlite:a.db/log" --format csv)
both("odd \"table" "t[1].a \"b: 1 -> 2\nt[1].ö: \"x\" -> null\n" "^$"
     "SELECT * FROM t" "\"a \"\"b\",ö\n2,\n"
     "UPDATE t SET \"a \"\"b\" = 2, \"ö\" = NULL")
both(tight "t[\"k\"].a: \"1\" -> 1\n" "^$" "SELECT a FROM t WHERE a = 1" "a\n1\n"
     "UPDATE t SET a = 1")
both(folded "t[\"A\"].v: \"picked\" -> \"new\"\n" "^$" "SELECT k, v FROM t ORDER BY v"
     "k,v\nA,new\na,other\n" "UPDATE t SET v = 'new' WHERE v = 'picked'")
up(0 "" "^$" "UPDATE t SET port = 1 WHERE name = 'no'" --source
   "t=sqlite:a.db/services" --write)

# Refused: all of it, and the file as it was.
file(SHA256 "${WORK}/a.db" was)
foreach(
  case
  "ports|UPDATE t SET port = 1|a table, and no view"
  "hidden|UPDATE t SET oid = 1|nothing names one row"
  "nope|UPDATE t SET oid = 1|no such table"
  "sqlite_master|UPDATE t SET name = 'x'|a table, and no view"
  "services|UPDATE t SET nope = 1|no such column 'nope'"
  "services|UPDATE t SET port = 'x'|'port' takes a whole number, not a string"
  "services|UPDATE t SET port = 1.5|'port' takes a whole number, not a real"
  "services|UPDATE t SET port = 99999999999999999999|integer past 64 bits"
  "services|UPDATE t SET name = 5|'name' takes a string, not a number"
  "services|UPDATE t SET size = '5'|which it would change"
  "services|UPDATE t SET load = TRUE|'load' takes a number, not a boolean"
  "services|UPDATE t SET name = NULL|t.1.: .*NOT NULL.*nothing is changed"
  "services|UPDATE t SET id = 9 WHERE id = 1|t.1.: .*FOREIGN KEY.*nothing is changed"
  "replacing|UPDATE t SET v = 'b' WHERE id = 1|t.1.: .*UNIQUE.*nothing is changed"
  "replacing|UPDATE t SET n = NULL WHERE id = 1|t.1.: .*NOT NULL.*nothing is changed"
  "computed|UPDATE t SET b = 10|the database computes 'b'"
  "skipping|UPDATE t SET v = 'new' WHERE v = 'picked'|its key is of 0 rows"
  "watched|UPDATE t SET v = 5|t.2.: .*UNIQUE.*nothing is changed"
  "services|DELETE FROM t|UPDATE is the one statement")
  string(REPLACE "|" ";" case "${case}")
  list(GET case 0 table)
  list(GET case 1 sql)
  list(GET case 2 why)
  up(2 "" "${why}" "${sql}" --source "t=sqlite:a.db/${table}" --write)
endforeach()
# The first rows are changed and undone where the last is refused.
up(2 "" "t.7.: .*CHECK.*nothing is changed"
   "UPDATE t SET port = 70000 WHERE id = 7" --source "t=sqlite:a.db/services" --write)
up(2 "" "one --source" "UPDATE t SET port = 1" --source
   "t=sqlite:a.db/services,u=sqlite:a.db/log")
up(2 "" "are a SELECT's" "UPDATE t SET port = 1" --source
   "t=sqlite:a.db/services" --format json)
up(2 "" "unable to open" "UPDATE t SET port = 1" --source "t=sqlite:none.db/t" --write)
if(EXISTS "${WORK}/none.db")
  message(FATAL_ERROR "a database was made")
endif()
file(SHA256 "${WORK}/a.db" now)
if(NOT was STREQUAL now OR EXISTS "${WORK}/a.db-journal")
  message(FATAL_ERROR "a refused run changed the file")
endif()

# Another program holds the database past the run's time.
file(WRITE "${WORK}/held.cmake" [=[
foreach(i RANGE 600)
  if(EXISTS a.db.held)
    break()
  endif()
  execute_process(COMMAND ${CMAKE_COMMAND} -E sleep 0.05)
endforeach()
execute_process(
  COMMAND "${QUERY}" "UPDATE t SET port = 1" --source "t=sqlite:a.db/services"
          --write --timeout-ms 400
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err)
file(WRITE a.db.done "")
if(NOT "${rc}" STREQUAL "2" OR NOT "${out}" STREQUAL ""
   OR NOT "${err}" MATCHES "ran past 400 ms|database is locked")
  message(FATAL_ERROR "held: ${rc}\n${out}${err}")
endif()
]=])
execute_process(
  COMMAND "${MAKE_DB}" --hold "${WORK}/a.db"
  COMMAND "${CMAKE_COMMAND}" "-DQUERY=${QUERY}" -P held.cmake
  WORKING_DIRECTORY "${WORK}"
  RESULTS_VARIABLE all
  ERROR_VARIABLE err)
if(NOT "${all}" STREQUAL "0;0")
  message(FATAL_ERROR "held: ${all}\n${err}")
endif()
# Rows that follow by a foreign key are counted beside the one that was chosen.
up(1 "t[1].code: \"x\" -> \"y\"\n" "^$" "UPDATE t SET code = 'y'" --source
   "t=sqlite:a.db/coded")
up(0 "t[1].code: \"x\" -> \"y\"\n" "2 more change" "UPDATE t SET code = 'y'" --source
   "t=sqlite:a.db/coded" --write)
up(0 "code\ny\ny\n" "^$" "SELECT code FROM follows" --source "sqlite:a.db/follows"
   --format csv)
