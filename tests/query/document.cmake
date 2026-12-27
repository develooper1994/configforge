# `query --document` (Q-4, D-317): a database, or a script of SQL, as one document; the
# documents that `convert --to sql` made a script of, back; and what is refused.
#
#   -DQUERY= -DCODEC= -DMAKE_DB=  -DWORK=<a directory of its own>
#   -DDATA=<tests/codec/data>  -DJSON= -DYAML= -DTOML= -DCBOR=ON|OFF

cmake_minimum_required(VERSION 3.10)

if(NOT JSON)
  message(STATUS "skipped: needs JSON")
  return()
endif()
file(REMOVE_RECURSE ${WORK})
file(MAKE_DIRECTORY ${WORK})

# run(<program> <expected-exit> <stderr regex or -> <args>...): sets out.
function(run program expect_rc err_re)
  execute_process(
    COMMAND ${program} ${ARGN}
    WORKING_DIRECTORY ${WORK}
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE text
    ERROR_VARIABLE err)
  set(shown "${ARGN}\nexit ${rc}\nstdout:\n${text}\nstderr:\n${err}")
  if(NOT rc EQUAL expect_rc)
    message(FATAL_ERROR "expected exit ${expect_rc}\n${shown}")
  endif()
  if(NOT err_re STREQUAL "-" AND NOT err MATCHES "${err_re}")
    message(FATAL_ERROR "stderr does not match '${err_re}'\n${shown}")
  endif()
  if(NOT rc EQUAL 0 AND NOT text STREQUAL "")
    message(FATAL_ERROR "a refusal wrote something\n${shown}")
  endif()
  set(out "${text}" PARENT_SCOPE)
endfunction()

function(equal what want)
  if(NOT out STREQUAL want)
    message(FATAL_ERROR "${what}:\n${out}\nnot\n${want}")
  endif()
endfunction()

# back(<document> <format> <args of convert>...): the document to a script and back, by
# the script and by a database made of it.
function(back doc format)
  run(${CODEC} 0 - convert ${doc} --as ${format} --to json)
  set(want "${out}")
  run(${CODEC} 0 - convert ${doc} --as ${format} --to sql ${ARGN} --out back.sql)
  run(${QUERY} 0 - --document --source sql:back.sql --format json)
  equal("${doc} from its script" "${want}")
  file(REMOVE ${WORK}/back.db)
  run(${MAKE_DB} 0 - back.sql back.db)
  run(${QUERY} 0 - --document --source sqlite:back.db --format json)
  equal("${doc} from its database" "${want}")
endfunction()

back(${DATA}/sql-nodes.json json --shape nodes)
back(${DATA}/sql-records.json json --key people=id --key orders=no --ref
     orders.buyer=people.id)
back(${DATA}/sql-records.json json --shape nodes)
back(${DATA}/sql-records.json json)
if(TOML)
  back(${DATA}/utf8.toml toml --shape nodes)
endif()
foreach(format yaml cbor msgpack bson plist json5 ubjson)
  execute_process(
    COMMAND ${CODEC} convert ${DATA}/sql-records.json --to ${format} --strict --out
            ${WORK}/doc.${format}
    RESULT_VARIABLE rc
    OUTPUT_QUIET ERROR_QUIET)
  if(rc EQUAL 0)
    back(doc.${format} ${format} --shape nodes)
  endif()
endforeach()

# 500 rows are one INSERT, and one more is another.
set(many "")
foreach(i RANGE 1 501)
  string(APPEND many ",${i}")
endforeach()
string(SUBSTRING "${many}" 1 -1 many)
file(WRITE ${WORK}/many.json "{\"a\": [${many}]}")
back(many.json json --shape nodes)

# script(<exit> <stderr regex> <text> <args>...)
function(script rc err_re text)
  file(WRITE ${WORK}/s.sql "${text}")
  run(${QUERY} ${rc} "${err_re}" --document --source sql:s.sql --format json ${ARGN})
  set(out "${out}" PARENT_SCOPE)
endfunction()

# What a script may not do, by the line.
set(no "^query: s\\.sql:2: not allowed: ")
set(two "CREATE TABLE a(x);\n")
script(2 "${no}" "${two}ATTACH 'x.db' AS y;")
script(2 "${no}" "${two}PRAGMA page_size = 512;")
script(2 "${no}" "${two}INSERT INTO a VALUES (abs(1));")
script(2 "${no}" "${two}SELECT load_extension('x');")
script(2 "${no}" "${two}INSERT INTO a SELECT x FROM a;")
script(2 "${no}" "${two}UPDATE a SET x = 1;")
script(2 "${no}" "${two}DELETE FROM a;")
script(2 "${no}" "${two}DROP TABLE a;")
script(2 "${no}" "${two}ALTER TABLE a ADD y;")
script(2 "${no}" "${two}CREATE VIEW v AS SELECT 1;")
script(2 "${no}" "${two}CREATE TEMP TABLE t(x);")
script(2 "${no}" "${two}CREATE TRIGGER t AFTER INSERT ON a BEGIN SELECT 1; END;")
script(2 "${no}" "${two}VACUUM INTO 'x.db';")
script(2 "${no}"
       "${two}WITH RECURSIVE c(n) AS (SELECT 1 UNION ALL SELECT n + 1 FROM c) SELECT 1 FROM c;")
script(2 "^query: s\\.sql:2: .*syntax error" "${two}nothing;")
script(2 "s\\.sql: its transaction is never committed" "BEGIN;${two}")
script(2 "s\\.sql: there is no table in it" "SELECT 1;")
if(EXISTS ${WORK}/x.db)
  message(FATAL_ERROR "a script made a file")
endif()

# Tables as they are: the order of the key, else of the rows; booleans; two names.
set(company
    "PRAGMA foreign_keys = OFF;
CREATE TABLE dept(id INTEGER PRIMARY KEY, name TEXT, open BOOLEAN);
CREATE TABLE emp(id INTEGER PRIMARY KEY, dept INT REFERENCES dept, boss INT REFERENCES emp(id));
CREATE TABLE log(m, rowid, flag BOOLEAN);
CREATE INDEX by_dept ON emp(dept);
INSERT INTO dept VALUES (2, 'b', 1), (1, 'a', 0);
INSERT INTO emp VALUES (3, 2, NULL), (1, 2, 3);
INSERT INTO log VALUES ('z', 2, 2), ('y', 1, NULL);")
script(0 - "${company}")
string(REGEX REPLACE "[ \n]" "" flat "${out}")
set(out "${flat}")
set(log "\"log\":[{\"m\":\"z\",\"rowid\":2,\"flag\":2},{\"m\":\"y\",\"rowid\":1,\"flag\":null}]")
equal("the tables"
      "{\"dept\":[{\"id\":1,\"name\":\"a\",\"open\":false},{\"id\":2,\"name\":\"b\",\"open\":true}],\"emp\":[{\"id\":1,\"dept\":2,\"boss\":3},{\"id\":3,\"dept\":2,\"boss\":null}],${log}}"
)
script(0 - "${company}" --nest emp.dept)
string(REGEX REPLACE "[ \n]" "" out "${out}")
equal("the tables in each other"
      "{\"dept\":[{\"id\":1,\"name\":\"a\",\"open\":false,\"emp\":[]},{\"id\":2,\"name\":\"b\",\"open\":true,\"emp\":[{\"id\":1,\"boss\":3},{\"id\":3,\"boss\":null}]}],${log}}"
)
script(2 "in rows that are in them" "${company}" --nest emp.boss)
script(2 "in another table already" "${company}" --nest emp.dept --nest emp.boss)
script(2 "'emp\\.none' is not one" "${company}" --nest emp.none)
script(2 "is no foreign key" "${company}" --nest emp.id)
script(2 "row 1, column 'dept': there is no row that it names"
       "${company}INSERT INTO emp VALUES (9, 0, 1);" --nest emp.dept)
script(2 "row 1, column 'dept': it names no row, and would be lost"
       "${company}INSERT INTO emp VALUES (9, NULL, 1);" --nest emp.dept)
script(2 "table 'c': its list has the name of something"
       "CREATE TABLE p(id INTEGER PRIMARY KEY, c); CREATE TABLE c(p REFERENCES p);
INSERT INTO p VALUES (1, 1); INSERT INTO c VALUES (1);" --nest c.p)
# The key that SQLite finds: by its collation, and by its type.
script(0 - "CREATE TABLE p(k TEXT COLLATE NOCASE PRIMARY KEY);
CREATE TABLE c(k TEXT REFERENCES p, n INT);
INSERT INTO p VALUES ('A'), ('b'); INSERT INTO c VALUES ('a', 1), ('B', 2), ('A', 3);" --nest c.k)
string(REGEX REPLACE "[ \n]" "" out "${out}")
equal("a key by its collation"
      "{\"p\":[{\"k\":\"A\",\"c\":[{\"n\":1},{\"n\":3}]},{\"k\":\"b\",\"c\":[{\"n\":2}]}]}")
# The cell that names a row is itself a key that others name.
script(0 - "CREATE TABLE p(k TEXT COLLATE NOCASE PRIMARY KEY);
CREATE TABLE c(k TEXT COLLATE NOCASE PRIMARY KEY REFERENCES p);
CREATE TABLE g(k TEXT REFERENCES c, n INT);
INSERT INTO p VALUES ('A'); INSERT INTO c VALUES ('a'); INSERT INTO g VALUES ('a', 1), ('A', 2);"
       --nest c.k --nest g.k)
string(REGEX REPLACE "[ \n]" "" out "${out}")
equal("a key that is a link too"
      "{\"p\":[{\"k\":\"A\",\"c\":[{\"g\":[{\"n\":1},{\"n\":2}]}]}]}")
script(0 - "CREATE TABLE p(k INTEGER PRIMARY KEY); CREATE TABLE c(k TEXT REFERENCES p, n INT);
INSERT INTO p VALUES (1), (2); INSERT INTO c VALUES ('2', 1), ('1', 2);" --nest c.k)
string(REGEX REPLACE "[ \n]" "" out "${out}")
equal("a key by its type"
      "{\"p\":[{\"k\":1,\"c\":[{\"n\":2}]},{\"k\":2,\"c\":[{\"n\":1}]}]}")
script(2 "not allowed" "CREATE TEMP TABLE c(x);")
script(2 "not allowed" "${two}CREATE TABLE c AS SELECT x FROM a;")
script(2 "not allowed" "CREATE TABLE c AS SELECT 1 AS x;")
script(2 "column 'x': text that is not UTF-8"
       "${two}INSERT INTO a VALUES (char(0) || CAST(x'c3' AS TEXT));")
string(ASCII 195 half)
script(2 "the name '.*' is not UTF-8" "CREATE TABLE a(\"${half}\");")
script(2 "table 'a', row 1, column 'x': a BLOB" "${two}INSERT INTO a VALUES (x'00');")

# What was recorded is input like any other.
file(READ ${DATA}/sql-records.sqlite.sql made)
# spoilt(<stderr regex> <from> <to>)
function(spoilt err_re from to)
  string(REPLACE "${from}" "${to}" text "${made}")
  if(text STREQUAL made)
    message(FATAL_ERROR "'${from}' is not in the script")
  endif()
  script(2 "${err_re}" "${text}")
endfunction()
spoilt("a version that this tool does not know" "(1,'orders','rec" "(2,'orders','rec")
spoilt("'ordres': there is no such table" "(1,'orders','rec" "(1,'ordres','rec")
spoilt("'shape': it is none" "(1,'orders','records'" "(1,'orders','rows'")
spoilt("a column is recorded that is not there" "('people','name','name'"
       "('people','nome','name'")
spoilt("a column of it is not recorded" "('people','name','name','string',0,NULL),\n" "")
spoilt("a column's type is none" "('people','name','name','string'"
       "('people','name','name','date'")
spoilt("is no path of names" "('people','name','name'" "('people','name','name[0]'")
spoilt("its path is another column's too" "('people','name','name'"
       "('people','name','id'")
spoilt("column 'n': it is not of the type" "('orders.items','n','n','int'"
       "('orders.items','n','n','string'")
spoilt("its parent is not there" "'orders','items','_id')" "'people2','items','_id')")
spoilt("column '_parent': there is no row that it names" "(1,'A1',0,'new')"
       "(1,'A9',0,'new')")
string(REGEX REPLACE "CREATE TABLE \"_configforge_columns\"[^\n]*\n" "" text "${made}")
string(REGEX REPLACE "INSERT INTO \"_configforge_columns\" VALUES[^;]*;" "" text "${text}")
script(2 "NOT NULL constraint failed: _configforge_made" "${text}")
string(REPLACE "\"n\" + 8" "\"n\" + 7" text "${text}")
script(2 "'_configforge_columns': the one of the two" "${text}")
script(2 "--nest: s\\.sql records" "${made}" --nest orders.buyer)
file(READ ${DATA}/sql-nodes.sqlite.sql made)
spoilt("the first node is the document" "(0,'','table',NULL)" "(0,'a','table',NULL)")
file(WRITE ${WORK}/more.sql "${made}")
file(REMOVE ${WORK}/more.db)
file(APPEND ${WORK}/more.sql "ALTER TABLE \"sql-nodes\" ADD COLUMN note TEXT;\n")
run(${MAKE_DB} 0 - more.sql more.db)
run(${QUERY} 2 "a column of it is not recorded" --document --source sqlite:more.db --format json)
# A table that is there already is left as it was, by a program that goes on behind an
# error too.
file(WRITE ${WORK}/there.sql "CREATE TABLE \"sql-nodes\"(seq, path, type, value);
INSERT INTO \"sql-nodes\" VALUES (7, 'mine', 'int', 1);
CREATE TABLE _configforge_made(a); INSERT INTO _configforge_made VALUES (8);\n")
file(REMOVE ${WORK}/there.db)
run(${MAKE_DB} 0 - there.sql there.db)
run(${MAKE_DB} 1 "already exists" --on ${DATA}/sql-nodes.sqlite.sql there.db)
run(${QUERY} 0 - --document --source sqlite:there.db --format json)
string(REGEX REPLACE "[ \n]" "" out "${out}")
equal("the table that was there"
      "{\"sql-nodes\":[{\"seq\":7,\"path\":\"mine\",\"type\":\"int\",\"value\":1}],\"_configforge_made\":[{\"a\":8}]}")

# The command line.
set(from --document --source sql:s.sql)
script(0 - "${two}")
run(${QUERY} 2 "^ConfigForge query" "SELECT 1" ${from} --format json)
run(${QUERY} 2 "^ConfigForge query" ${from})
run(${QUERY} 2 "^ConfigForge query" ${from} --format json --stats)
run(${QUERY} 2 "^ConfigForge query" --document --format json)
run(${QUERY} 2 "holds one table" ${from} --format csv)
run(${QUERY} 2 "--name" ${from} --format json --name x)
run(${QUERY} 2 "reads one source" ${from} --source sql:s.sql --format json)
run(${QUERY} 2 "is no table of a database" --document --source many.json --format json)
run(${QUERY} 2 "cannot read 'none.sql'" --document --source sql:none.sql --format json)
run(${QUERY} 2 "more than 1 rows" --document --source sql:back.sql --format json
    --max-rows 1)
run(${QUERY} 2 "more than 9 bytes" --document --source sql:back.sql --format json
    --max-input-bytes 9)
# Entries that are tables, two of one name among them.
run(${QUERY} 0 - --document --source sqlite:back.db/many,b=sqlite:back.db/many --format json)
run(${QUERY} 2 "two sources are named 'b'" --document --source
    b=sqlite:back.db/many,x.b=sqlite:back.db/many --format json)
if(TOML)
  script(0 - "${two}INSERT INTO a VALUES (NULL);")
  run(${QUERY} 2 "a null, which toml cannot hold" ${from} --format toml)
endif()
# What a database has beside its tables is counted, and not in the document.
file(WRITE ${WORK}/view.sql
     "CREATE TABLE a(x); INSERT INTO a VALUES (1); CREATE VIEW v AS SELECT x FROM a;"
     "CREATE TRIGGER g AFTER INSERT ON a BEGIN DELETE FROM a; END;")
run(${MAKE_DB} 0 - view.sql view.db)
run(${QUERY} 0 "not in the document: 1 views, 1 triggers" --document --source
    sqlite:view.db --format json)
file(REMOVE_RECURSE ${WORK})
