# Q-14-m: a statement as a C function that needs no SQL (D-334).
#
# Run with -DQUERY=<configforge-query> -DBUSY=<the program made of data/busy.inc>
# -DDATA=<data> -DWORK=<a directory of its own>. data/busy.inc is what the tool writes
# for data/busy.sql: after a change of the writer, `cmake -DWRITE=ON ...` makes it again.
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
file(READ "${DATA}/busy.sql" sql)
string(STRIP "${sql}" sql)
string(REPLACE "\r\n" "\n" sql "${sql}")
set(source "s=${DATA}/busy.yaml#site.\"the services\"")

function(query want out_var)
  execute_process(
    COMMAND "${QUERY}" ${ARGN}
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
  if(NOT "${rc}" STREQUAL "${want}")
    message(FATAL_ERROR "${ARGN}\nexpected exit ${want}, got ${rc}\n${out}${err}")
  endif()
  string(REPLACE "\r\n" "\n" out "${out}")
  set(${out_var} "${out}" PARENT_SCOPE)
  set(err "${err}" PARENT_SCOPE)
endfunction()

query(0 made "${sql}" --source "${source}" --emit-c busy)
string(REGEX REPLACE "\\(ConfigForge [0-9.]+\\)" "(ConfigForge)" made "${made}")
if(WRITE)
  file(WRITE "${DATA}/busy.inc" "${made}")
  return()
endif()
file(READ "${DATA}/busy.inc" kept)
string(REPLACE "\r\n" "\n" kept "${kept}")
if(NOT made STREQUAL kept)
  file(WRITE "${WORK}/busy.inc" "${made}")
  message(FATAL_ERROR "data/busy.inc is not what the tool writes: ${WORK}/busy.inc")
endif()

# The rows of the function are the rows of the statement.
query(0 want "${sql}" --source "${source}" --format csv)
string(LENGTH "name,port\n" head)
string(SUBSTRING "${want}" ${head} -1 want)
string(REPLACE "\"ca\"\"che?\"" "ca\"che?" want "${want}")
execute_process(COMMAND "${BUSY}" "${DATA}/busy.yaml" RESULT_VARIABLE rc
                OUTPUT_VARIABLE out)
string(REPLACE "\r\n" "\n" out "${out}")
string(REGEX MATCH "^[^\n]*\n" first "${want}")
if(NOT "${rc}" STREQUAL "0" OR NOT out STREQUAL "${want}--\n${first}")
  message(FATAL_ERROR "exit ${rc}\n${out}\nthe statement gives\n${want}")
endif()

# What wants more than one record at a time is refused, and nothing is written.
function(refuses why sql)
  query(2 out "${sql}" --source "${source}" --emit-c busy ${ARGN})
  if(NOT out STREQUAL "" OR NOT err MATCHES "${why}")
    message(FATAL_ERROR "${sql}\nexpected '${why}', got ${out}${err}")
  endif()
endfunction()
refuses("want the rows in memory" "SELECT name FROM s ORDER BY name LIMIT 1")
refuses("a result is a column" "SELECT upper(name) FROM s")
refuses("a result is a column" "SELECT count(*) FROM s")
refuses("LIKE is not written" "SELECT name FROM s WHERE name LIKE 'a%'")
refuses("a text is compared with a number" "SELECT name FROM s WHERE name = 1")
refuses("one source is read" "SELECT a.name FROM s a JOIN s b ON a.name = b.name")
refuses("asked for twice" "SELECT name, name FROM s")
query(2 out "SELECT name FROM s" --source "${source}" --emit-c "Not a name")
if(NOT err MATCHES "a function of C")
  message(FATAL_ERROR "${err}")
endif()
query(2 out "SELECT path FROM s" --source "s=${DATA}/busy.yaml" --emit-c busy)
if(NOT err MATCHES "a document's records")
  message(FATAL_ERROR "${err}")
endif()

# A real is printed with every digit that makes it: SQLite's own text has 15.
file(WRITE "${WORK}/real.yaml" "s: [{r: 9007199254740992.0}, {r: 0.1}, {r: 1.0}]\n")
query(0 out "SELECT r FROM s" --source "s=${WORK}/real.yaml#s" --format csv)
if(NOT out STREQUAL "r\n9007199254740992.0\n0.1\n1.0\n")
  message(FATAL_ERROR "${out}")
endif()
