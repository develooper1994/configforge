# Y-43 (D-246): the pilot. One statement, run unedited over a YAML, a TOML
# and a CBOR document each joined to a real SQLite table, returns exactly
# changed, missing, unreported, in that order, with the output types
# checked. Then the refusals, the limits and the records.
#
# Run with -DQUERY=<configforge-query> -DMAKE_DB=<query_make_db>
# -DWORK=<a directory of its own> and -DYAML, -DTOML, -DCBOR as built.
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
set(DATA "${CMAKE_CURRENT_LIST_DIR}/data")
set(DB "${WORK}/inventory.db")

# q_run(<name> <expected-exit> <arg>...): sets q_out and q_err.
function(q_run name expected)
  execute_process(
    COMMAND "${QUERY}" ${ARGN}
    WORKING_DIRECTORY "${WORK}"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
  if(NOT "${rc}" STREQUAL "${expected}")
    message(
      FATAL_ERROR "${name}: expected exit ${expected}, got ${rc}\n${out}${err}")
  endif()
  set(q_out "${out}" PARENT_SCOPE)
  set(q_err "${err}" PARENT_SCOPE)
endfunction()

# q_refused(<name> <pattern> <arg>...): exit 2, the pattern on standard
# error, nothing on standard output.
function(q_refused name pattern)
  q_run(${name} 2 ${ARGN})
  if(NOT "${q_out}" STREQUAL "")
    message(FATAL_ERROR "${name}: printed a result on a refusal:\n${q_out}")
  endif()
  if(NOT "${q_err}" MATCHES "${pattern}")
    message(FATAL_ERROR "${name}: no match for ${pattern} in\n${q_err}")
  endif()
endfunction()

function(expect name text pattern)
  if(NOT "${text}" MATCHES "${pattern}")
    message(FATAL_ERROR "${name}: no match for ${pattern} in\n${text}")
  endif()
endfunction()

execute_process(COMMAND "${MAKE_DB}" "${DATA}/inventory.sql" "${DB}"
                RESULT_VARIABLE made)
if(NOT made EQUAL 0)
  message(FATAL_ERROR "the inventory database was not made")
endif()

# The research's statement, unchanged.
string(
  CONCAT SQL "SELECT s.name, s.port AS configured_port, "
         "r.port AS registered_port FROM docs.services AS s "
         "LEFT JOIN inventory.registrations AS r ON r.name = s.name "
         "WHERE r.name IS NULL OR r.port IS NULL OR r.port <> s.port "
         "ORDER BY s.name;")
set(INV "inventory.registrations=sqlite:${DB}/registrations")

# A real of the source is staged as it is, in a build without CF_WITH_REAL too.
q_run(real 0 "SELECT x, count(x) AS n FROM readings GROUP BY x" --source
      "inventory.readings=sqlite:${DB}/readings" --format csv)
expect(real "${q_out}" "1\\.25,1")

# Output must remain typed even for SQLite cells with no native JSON type.
set(BLOB_SQL "SELECT X'4142' AS data, X'' AS empty")
q_run(blob_json 0 "${BLOB_SQL}" --source "${INV}" --format json)
set(BLOB_JSON [=[[
  {"data": {"$blob": "4142"}, "empty": {"$blob": ""}}
]
]=])
if(NOT "${q_out}" STREQUAL "${BLOB_JSON}")
  message(FATAL_ERROR "blob_json: unexpected representation:
${q_out}")
endif()
q_run(blob_csv 0 "${BLOB_SQL}" --source "${INV}" --format csv)
expect(blob_csv "${q_out}" "x'4142',x''")

set(COMMENT_SQL "${WORK}/comment.sql")
file(WRITE "${COMMENT_SQL}" "SELECT 42 AS answer; -- line comment
/* trailing comment */
")
q_run(comment_tail 0 "${COMMENT_SQL}" --source "${INV}")
expect(comment_tail "${q_out}" "42")

execute_process(COMMAND "${MAKE_DB}" --sqlite-version
                OUTPUT_VARIABLE SQLITE_VERSION OUTPUT_STRIP_TRAILING_WHITESPACE)
if(SQLITE_VERSION VERSION_GREATER_EQUAL "3.37")
  set(STRICT_SQL "${WORK}/strict.sql")
  set(STRICT_DB "${WORK}/strict.db")
  file(WRITE "${STRICT_SQL}"
       "CREATE TABLE sample(v ANY) STRICT; INSERT INTO sample VALUES ('000123');")
  execute_process(COMMAND "${MAKE_DB}" "${STRICT_SQL}" "${STRICT_DB}"
                  RESULT_VARIABLE made_strict)
  if(NOT made_strict EQUAL 0)
    message(FATAL_ERROR "the STRICT database was not made")
  endif()
  q_run(strict_any 0 "SELECT v FROM sample" --source "sample=sqlite:${STRICT_DB}/sample"
        --format json)
  expect(strict_any "${q_out}" [=["v": "000123"]=])
endif()

if(JSON_READER)
  set(RECORDS "${WORK}/record_types.json")
  file(WRITE "${RECORDS}" [=[{"records":[{"port":8080},{"port":{"primary":8081}}]}]=])
  q_refused(record_types "where a scalar is required" "SELECT port FROM sample"
            --source "sample=${RECORDS}#records")
endif()

if(NOT PQ)
  q_refused(no_libpq "built without CF_WITH_PQ" "SELECT a FROM t" --source
            "t=postgres:p/s.t")
endif()

string(
  CONCAT TABLE "name        configured_port  registered_port\n"
         "changed     443              444\n"
         "missing     443              NULL\n"
         "unreported  443              NULL\n")
string(
  CONCAT JSON "[\n"
         "  {\"name\": \"changed\", \"configured_port\": 443, "
         "\"registered_port\": 444},\n"
         "  {\"name\": \"missing\", \"configured_port\": 443, "
         "\"registered_port\": null},\n"
         "  {\"name\": \"unreported\", \"configured_port\": 443, "
         "\"registered_port\": null}\n]\n")

# One lane a document, the SQL not edited.
set(ran "")
foreach(lane yaml toml cbor)
  string(TOUPPER ${lane} flag)
  if(NOT ${flag} OR NOT EXISTS "${DATA}/services.${lane}")
    message("skipped: the ${lane} lane (no reader or no fixture); "
            "Y-43 is not done until every lane runs")
    continue()
  endif()
  set(SRC "docs.services=${DATA}/services.${lane}#services,${INV}")
  q_run(${lane} 0 "${SQL}" --source "${SRC}")
  if(NOT "${q_out}" STREQUAL "${TABLE}")
    message(FATAL_ERROR "${lane}: the rows are not changed, missing, "
                        "unreported:\n${q_out}")
  endif()
  # The types: the name a string, the ports numbers, NULL as null.
  q_run(${lane}_json 0 "${SQL}" --source "${SRC}" --format json)
  if(NOT "${q_out}" STREQUAL "${JSON}")
    message(FATAL_ERROR "${lane}_json: the typed rows differ:\n${q_out}")
  endif()
  list(APPEND ran ${lane})
endforeach()
message("lanes run: ${ran}")

# The two --source forms are the same: one comma list, or one flag each.
if(YAML)
  q_run(forms 0 "${SQL}" --source "docs.services=${DATA}/services.yaml#services"
        --source "${INV}")
  if(NOT "${q_out}" STREQUAL "${TABLE}")
    message(FATAL_ERROR "forms: two --source flags differ from one list")
  endif()
  set(SRC "docs.services=${DATA}/services.yaml#services,${INV}")

  # Refused: everything but reading, and every error, with no rows.
  set(attach "ATTACH DATABASE 'x.db' AS x")
  q_refused(attach "not allowed" "${attach}" --source "${SRC}")
  q_refused(pragma "not allowed" "PRAGMA table_info(registrations)" --source
            "${SRC}")
  set(insert "INSERT INTO inventory.registrations VALUES ('a', 1)")
  q_refused(insert "not allowed" "${insert}" --source "${SRC}")
  q_refused(function "not allowed" "SELECT random()" --source "${SRC}")
  # Two statements, from a file: a CMake argument cannot hold a ';'.
  file(WRITE "${WORK}/two.sql" "SELECT 1;\nSELECT 2;\n")
  q_refused(two "one statement only" "${WORK}/two.sql" --source "${SRC}")
  q_refused(table "no such table" "SELECT * FROM nope" --source "${SRC}")
  q_refused(file "cannot open" "SELECT 1" --source "${DATA}/none.yaml")
  set(twice "a=${DATA}/services.yaml,a=${DATA}/services.yaml")
  q_refused(names "two sources are named main.a" "SELECT 1" --source "${twice}")
  q_refused(empty "an empty --source entry" "SELECT 1" --source
            "${DATA}/services.yaml,,${DATA}/big.yaml")
  q_refused(big "past 64 bits at 'services\\[0\\]\\.port'" "SELECT * FROM big"
            --source "${DATA}/big.yaml")

  # --stats: a line a phase on standard error, and the same result.
  set(stats "SELECT name FROM services ORDER BY name")
  q_run(plain 0 "${stats}" --source "${DATA}/services.yaml#services,${INV}")
  set(rows "${q_out}")
  q_run(stats 0 "${stats}" --source "${DATA}/services.yaml#services,${INV}"
        --stats)
  if(NOT "${q_out}" STREQUAL "${rows}")
    message(FATAL_ERROR "stats: --stats changed the result:\n${q_out}")
  endif()
  set(phase "[0-9]+ ms, peak [0-9]+ KiB( so far)?")
  string(CONCAT phases "^query: stats: decode: ${phase}\n"
         "query: stats: staging: ${phase}, 7 rows, [1-9][0-9]* bytes\n"
         "query: stats: operators: ${phase}, 4 rows\n$")
  expect(stats "${q_err}" "${phases}")

  # The limits: a source past its rows, a result past its rows.
  set(MANY "${WORK}/many.yaml")
  execute_process(COMMAND "${MAKE_DB}" --members 100001 "${MANY}"
                  RESULT_VARIABLE made)
  if(NOT made EQUAL 0)
    message(FATAL_ERROR "the large fixture was not made")
  endif()
  q_refused(rows "more than 100000 rows, the limit of a source"
            "SELECT count(*) FROM many" --source "${MANY}")
  file(REMOVE "${MANY}")
  string(
    CONCAT CROSS "SELECT 1 FROM s AS a, s AS b, s AS c, s AS d, s AS e, "
           "s AS f, s AS g")
  q_refused(result "more than 10000 rows, the limit" "${CROSS}" --source
            "s=${DATA}/services.yaml#services")
  # Well inside every limit, the same tables answer.
  q_run(bounded 0 "SELECT count(*) AS n FROM s AS a, s AS b" --source
        "s=${DATA}/services.yaml#services")
  expect(bounded "${q_out}" "\n16\n")

  # Records: a column found in the third member only is a column, NULL in
  # the others.
  q_run(late 0 "SELECT name, owner FROM s ORDER BY name" --source
        "s=${DATA}/services-late.yaml#services" --format json)
  expect(late "${q_out}" "\"name\": \"missing\", \"owner\": \"ops\"")
  expect(late_null "${q_out}" "\"name\": \"same\", \"owner\": null")

  # The node view: absent and null differ, paths are reversible.
  set(node "SELECT path, type, value FROM services")
  string(APPEND node " WHERE path = 'services[1].port'")
  q_run(nodes 0 "${node}" --source "${DATA}/services.yaml" --format json)
  set(want "\"path\": \"services\\[1\\]\\.port\", \"type\": \"int\"")
  expect(nodes "${q_out}" "${want}, \"value\": 443")
else()
  message("skipped: the refusals and limits need the yaml reader")
endif()
file(REMOVE "${DB}")
