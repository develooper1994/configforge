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
foreach(dialect sqlite postgres)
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

# The options and what they go with.
sq(2 "needs --shape nodes" ${doc} --to sql)
sq(2 "--dialect is sqlite or postgres" ${doc} --to sql --shape nodes --dialect x)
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
file(REMOVE_RECURSE ${WORK})
