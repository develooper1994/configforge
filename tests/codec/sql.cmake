# `convert --to sql` (Q-2, D-315): the script of a document's nodes, and what is
# refused. sql_run.c runs scripts and holds their rows to the document.
#
#   -DCODEC=<the program>  -DWORK=<a directory of its own>  -DJSON=ON|OFF

cmake_minimum_required(VERSION 3.10)

if(NOT JSON OR NOT REAL)
  message(STATUS "skipped: needs JSON and reals")
  return()
endif()

file(REMOVE_RECURSE ${WORK})
file(MAKE_DIRECTORY ${WORK})
set(DATA ${CMAKE_CURRENT_LIST_DIR}/data)

# sq(<expected-exit> <stderr regex or -> <args>...): sets sq_out.
function(sq expect_rc err_re)
  execute_process(
    COMMAND ${CODEC} convert ${ARGN}
    WORKING_DIRECTORY ${WORK}
    INPUT_FILE ${DATA}/sql-nodes.json
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
  set(shown "convert ${ARGN}\nexit ${rc}\nstdout:\n${out}\nstderr:\n${err}")
  if(NOT rc EQUAL expect_rc)
    message(FATAL_ERROR "expected exit ${expect_rc}\n${shown}")
  endif()
  if(NOT err_re STREQUAL "-" AND NOT err MATCHES "${err_re}")
    message(FATAL_ERROR "stderr does not match '${err_re}'\n${shown}")
  endif()
  if(NOT rc EQUAL 0 AND NOT out STREQUAL "")
    message(FATAL_ERROR "a refusal wrote something\n${shown}")
  endif()
  set(sq_out "${out}" PARENT_SCOPE)
endfunction()

function(same a b)
  execute_process(COMMAND ${CMAKE_COMMAND} -E compare_files ${a} ${b}
                  RESULT_VARIABLE rc)
  if(NOT rc EQUAL 0)
    file(READ ${a} made)
    message(FATAL_ERROR "${a} is not ${b}\n${made}")
  endif()
endfunction()

set(doc ${DATA}/sql-nodes.json)
foreach(dialect sqlite postgres duckdb)
  sq(0 - ${doc} --to sql --shape nodes --dialect ${dialect} --out ${dialect}.sql)
  same(${WORK}/${dialect}.sql ${DATA}/sql-nodes.${dialect}.sql)
endforeach()
# SQLite is the dialect that is not named, and standard output has the same bytes.
execute_process(
  COMMAND ${CODEC} convert ${doc} --to sql --shape nodes
  OUTPUT_FILE ${WORK}/stdout.sql
  RESULT_VARIABLE rc)
same(${WORK}/stdout.sql ${WORK}/sqlite.sql)

# A name for the table, and names that no table can have.
sq(0 - ${doc} --to sql --shape nodes --table "a\"b")
if(NOT sq_out MATCHES "CREATE TABLE \"a\"\"b\" ")
  message(FATAL_ERROR "the name is not quoted\n${sq_out}")
endif()
sq(2 "are the script's own" ${doc} --to sql --shape nodes --table _ConfigForge)
sq(2 "are the script's own" ${doc} --to sql --shape nodes --table
   _configforge_COLUMNS)
sq(0 - ${doc} --to sql --shape nodes --table _configforge_x)
sq(2 "begin with sqlite_" ${doc} --to sql --shape nodes --table SQLite_x)
sq(0 - ${doc} --to sql --shape nodes --table SQLite_x --dialect postgres)
string(RANDOM LENGTH 64 ALPHABET ab long)
sq(2 "at 63 bytes" ${doc} --to sql --shape nodes --table ${long} --dialect
   postgres)
sq(0 - ${doc} --to sql --shape nodes --table ${long})
sq(2 "needs a name" - --as json --to sql --shape nodes)

# What SQL cannot hold, by its path, with nothing written.
file(WRITE ${WORK}/nul.json "{\"a\": [\"x\", {\"b c\": \"y\\u0000z\"}]}")
sq(1 "a\\[1\\]\\.\"b c\": text with a NUL byte, which SQL cannot hold" nul.json
   --to sql --shape nodes)
sq(1 - nul.json --to sql --shape nodes --out nul.sql)
if(EXISTS ${WORK}/nul.sql)
  message(FATAL_ERROR "a refusal left a file")
endif()

# The later of two values is the member, in both shapes.
file(WRITE ${WORK}/twice.json
     "{\"a\": [{\"b\": 1, \"c\": 0, \"b\": \"x\"}, {\"b\": \"y\", \"c\": 1}]}")
sq(0 - twice.json --to sql --shape nodes)
if(NOT sq_out MATCHES "\\(3,'a\\[0\\]\\.c','int',0\\),\n\\(4,'a\\[0\\]\\.b','string','x'\\),\n\\(5,")
  message(FATAL_ERROR "a value that was replaced is there\n${sq_out}")
endif()
sq(0 - twice.json --to sql)
if(NOT sq_out MATCHES "\\(1,0,0,'x'\\),\n\\(2,1,1,'y'\\);")
  message(FATAL_ERROR "a value that was replaced is there\n${sq_out}")
endif()

# The options and what they go with.
sq(2 "--shape is records or nodes" ${doc} --to sql --shape x)
sq(2 "--dialect is sqlite, postgres or duckdb" ${doc} --to sql --shape nodes --dialect x)
sq(2 "no compact form" ${doc} --to sql --shape nodes --compact)
sq(2 "are for --to sql" ${doc} --to json --table t)
sq(2 "no format called 'sql'|unknown|'sql'" ${WORK}/sqlite.sql --as sql --to json)
if(INI)
  file(WRITE ${WORK}/a.ini "[s]\nport = 8080\n")
  sq(0 "ini carries no types" a.ini --to sql --shape nodes)
  if(NOT sq_out MATCHES "'s\\.port','string','8080'")
    message(FATAL_ERROR "a text without a type did not stay one\n${sq_out}")
  endif()
endif()

# The tables of a document (Q-3, D-316): not related, one to one, one to many in
# two levels, a value that refers to another list, and one that goes round.
set(doc ${DATA}/sql-records.json)
set(related --key people=id --key orders=no --ref orders.buyer=people.id --ref
            people.boss=people.id)
foreach(dialect sqlite postgres duckdb)
  sq(0 - ${doc} --to sql ${related} --dialect ${dialect} --out ${dialect}.sql)
  same(${WORK}/${dialect}.sql ${DATA}/sql-records.${dialect}.sql)
endforeach()

# no(<stderr regex> <document> <args>...): exit 1, by the document's path.
function(no err_re text)
  file(WRITE ${WORK}/no.json "${text}")
  sq(1 "${err_re}" no.json --to sql ${ARGN})
endfunction()
set(nodes "; --shape nodes holds it")
no("^codec convert: a: is not a list of tables${nodes}" "{\"a\": 1}")
no("a: is not a list of tables${nodes}" "{\"a\": [1]}")
no("a: is not a list of tables${nodes}" "{\"a\": []}")
no("the document: there is no list of tables in it" "{}")
no("a\\[0\\]: a table with nothing in it" "{\"a\": [{}]}")
no("a\\[1\\]\\.b: a table with nothing in it" "{\"a\": [{\"c\": 1}, {\"b\": {}}]}")
no("a\\[0\\]\\.b\\[0\\]: a list in a list" "{\"a\": [{\"b\": [[], [1]]}]}"
   --table t --shape records --dialect postgres --key t=b)
no("a\\[1\\]: is not of one kind" "{\"a\": [{\"b\": 1}, 2]}")
no("a\\[1\\]\\.b: is not of one kind" "{\"a\": [{\"b\": 1}, {\"b\": {\"c\": 1}}]}")
no("a\\[1\\]\\.b: is not of one type" "{\"a\": [{\"b\": 1}, {\"b\": 1.0}]}")
no("a\\[0\\]\\.b: is null, and other" "{\"a\": [{\"b\": null}, {\"c\": 1}]}")
no("a\\[1\\]\\.b: is an empty list, and other"
   "{\"a\": [{\"c\": 1}, {\"b\": []}]}")
no("a\\[0\\]\\.b: a number of more digits" "{\"a\": [{\"b\": 18446744073709551615}]}")
no("a\\[0\\]\\.b: -0\\.0, whose sign" "{\"a\": [{\"b\": -0.0}]}")
no("a\\[0\\]\\._pos: _id, _pos and _parent are" "{\"a\": [{\"_pos\": 1}]}")
no("'(B|b)': another name differs from it in case alone, and DuckDB"
   "{\"a\": [{\"b\": 1, \"B\": 1}]}" --dialect duckdb)
no("a\\[0\\]\\._ID: _id, _pos and _parent are" "{\"a\": [{\"_ID\": 1}]}" --dialect duckdb)
sq(2 "--copy is for --dialect postgres" no.json --to sql --copy --dialect duckdb)
foreach(name ctid xmin cmin xmax cmax tableoid)
  no("a\\[0\\]\\.${name}: a column of PostgreSQL's own has that name${nodes}"
     "{\"a\": [{\"${name}\": 1}]}" --dialect postgres)
  sq(0 - no.json --to sql)
endforeach()
no("'(B|b)': another name differs from it in case" "{\"a\": [{\"b\": 1, \"B\": 1}]}")
no("'(A|a)': another name differs from it in case"
   "{\"a\": [{\"b\": 1}], \"A\": [{\"b\": 1}]}")
no("a\\[1\\]\\.b: another record has this value" "{\"a\": [{\"b\": 1}, {\"b\": 1}]}"
   --key a=b)
no("a\\[1\\]: a key is not null and in every" "{\"a\": [{\"b\": 1}, {\"c\": 1}]}"
   --key a=b)
no("'a=c': --key is <table>=<column>" "{\"a\": [{\"b\": 1}]}" --key a=c)
no("a key is an integer or a text" "{\"a\": [{\"b\": true}]}" --key a=b)
no("a\\[0\\]\\.b: no record has the value"
   "{\"a\": [{\"b\": 1}], \"c\": [{\"d\": 2}]}" --ref a.b=c.d)
no("are not both" "{\"a\": [{\"b\": 1}], \"c\": [{\"d\": \"2\"}]}" --ref a.b=c.d)
no("there is no such" "{\"a\": [{\"b\": 1}]}" --ref a.b=c.d)
no("--table names the one list" "{\"a\": [{\"b\": 1}], \"c\": [{\"d\": 2}]}"
   --table t)
file(WRITE ${WORK}/ok.json "{\"a\": [{\"b\": -0.0, \"B\": \"x\"}]}")
sq(0 - ok.json --to sql --dialect postgres --table "t t")
if(NOT sq_out MATCHES "INSERT INTO \"t t\" VALUES\n\\(1,0,'-0\\.0'::float8,'x'\\);")
  message(FATAL_ERROR "postgres keeps both\n${sq_out}")
endif()
sq(2 "--key and --ref are for --shape records" ok.json --to sql --shape nodes
   --key a=b)
if(CSV)
  file(WRITE ${WORK}/list.csv "n,p\nx,1\n")
  sq(0 - list.csv --to sql)
  if(NOT sq_out MATCHES "\\(1,'list','records',NULL,'rows','_id'\\)")
    message(FATAL_ERROR "a csv's list has the file's name\n${sq_out}")
  endif()
endif()

# --copy (Q-5, D-318): the rows as COPY has them, for psql.
foreach(shape nodes records)
  sq(0 - ${DATA}/sql-${shape}.json --to sql --shape ${shape} --dialect postgres
     --copy --out ${WORK}/copy.sql)
  same(${WORK}/copy.sql ${DATA}/sql-${shape}.copy.sql)
endforeach()
sq(2 "--copy is for --dialect postgres" ${doc} --to sql --copy)
sq(2 "are for --to sql" ${doc} --to json --copy)

file(REMOVE_RECURSE ${WORK})
