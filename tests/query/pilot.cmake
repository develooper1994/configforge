# Y-43 (D-246): the pilot. One statement, run unedited over a YAML, a TOML
# and a CBOR document each joined to a real SQLite table, returns exactly
# changed, missing, unreported, in that order, with the output types
# checked. Then the refusals, the limits and the records.
#
# Run with -DQUERY=<configforge-query> -DMAKE_DB=<query_make_db>
# -DWORK=<a directory of its own> and -DYAML, -DTOML, -DCBOR as built.
cmake_policy(SET CMP0057 NEW) # if(... IN_LIST ...)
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

# Q-1 (D-314): the rows in every format that is written, byte for byte as hex,
# each read back by hand once. A format without a line here fails.
set(ROWS "SELECT name, port FROM registrations WHERE port > 0 ORDER BY port")
set(REG --source "registrations=sqlite:${DB}/registrations")
q_run(bogus 2 "${ROWS}" ${REG} --format bogus)
string(REGEX REPLACE "^.*these are: table json csv ?([^\n]*)\n.*$" "\\1"
                     written "${q_err}")
string(REPLACE " " ";" written "json ${written}")
string(CONCAT hex_bson
              "52000000046e004a0000000330001e000000026e616d650005000000"
              "73616d650010706f727400bb0100000003310021000000026e616d65"
              "00080000006368616e6765640010706f727400bc010000000000")
string(CONCAT hex_cbor
              "bf616e9fbf646e616d656473616d6564706f72741901bbffbf646e61"
              "6d65676368616e67656464706f72741901bcffffff")
string(CONCAT hex_json
              "7b0a2020226e223a205b0a202020207b0a202020202020226e616d65"
              "223a202273616d65222c0a20202020202022706f7274223a20343433"
              "0a202020207d2c0a202020207b0a202020202020226e616d65223a20"
              "226368616e676564222c0a20202020202022706f7274223a20343434"
              "0a202020207d0a20205d0a7d0a")
string(CONCAT hex_hcl
              "6e203d205b7b0a202020206e616d65203d202273616d65220a202020"
              "20706f7274203d203434330a7d2c207b0a202020206e616d65203d20"
              "226368616e676564220a20202020706f7274203d203434340a7d5d0a")
string(CONCAT hex_hocon
              "6e203d205b7b0a202020206e616d65203d202273616d65220a202020"
              "20706f7274203d203434330a7d2c207b0a202020206e616d65203d20"
              "226368616e676564220a20202020706f7274203d203434340a7d5d0a")
string(CONCAT hex_bplist
              "62706c6973743030516e546e616d655473616d6554706f72741101bb"
              "d201030204546e616d65576368616e67656454706f72741101bcd206"
              "080709a2050ad1000b080a0f14191c21262e33363b3e000000000000"
              "0101000000000000000d000000000000000c0000000000000041")
string(CONCAT hex_plist
              "3c3f786d6c2076657273696f6e3d22312e302220656e636f64696e67"
              "3d225554462d38223f3e0a3c21444f435459504520706c6973742050"
              "55424c494320222d2f2f4170706c652f2f44544420504c4953542031"
              "2e302f2f454e222022687474703a2f2f7777772e6170706c652e636f"
              "6d2f445444732f50726f70657274794c6973742d312e302e64746422"
              "3e0a3c706c6973742076657273696f6e3d22312e30223e0a3c646963"
              "743e0a093c6b65793e6e3c2f6b65793e0a093c61727261793e0a0909"
              "3c646963743e0a0909093c6b65793e6e616d653c2f6b65793e0a0909"
              "093c737472696e673e73616d653c2f737472696e673e0a0909093c6b"
              "65793e706f72743c2f6b65793e0a0909093c696e74656765723e3434"
              "333c2f696e74656765723e0a09093c2f646963743e0a09093c646963"
              "743e0a0909093c6b65793e6e616d653c2f6b65793e0a0909093c7374"
              "72696e673e6368616e6765643c2f737472696e673e0a0909093c6b65"
              "793e706f72743c2f6b65793e0a0909093c696e74656765723e343434"
              "3c2f696e74656765723e0a09093c2f646963743e0a093c2f61727261"
              "793e0a3c2f646963743e0a3c2f706c6973743e0a")
string(CONCAT hex_bencode
              "64313a6e6c64343a6e616d65343a73616d65343a706f727469343433"
              "656564343a6e616d65373a6368616e676564343a706f727469343434"
              "65656565")
string(CONCAT hex_ion
              "e00100eaee928183de8e87bc816e846e616d6584706f7274de9c8abe"
              "99da8b8473616d658c2201bbdd8b876368616e6765648c2201bc")
string(CONCAT hex_json5
              "7b0a2020226e223a205b0a202020207b0a202020202020226e616d65"
              "223a202273616d65222c0a20202020202022706f7274223a20343433"
              "0a202020207d2c0a202020207b0a202020202020226e616d65223a20"
              "226368616e676564222c0a20202020202022706f7274223a20343434"
              "0a202020207d0a20205d0a7d0a")
string(CONCAT hex_jsonl
              "7b226e616d65223a2273616d65222c22706f7274223a3434337d0a7b"
              "226e616d65223a226368616e676564222c22706f7274223a3434347d"
              "0a")
string(CONCAT hex_msgpack
              "df00000001a16edd00000002df00000002a46e616d65a473616d65a4"
              "706f7274cd01bbdf00000002a46e616d65a76368616e676564a4706f"
              "7274cd01bc")
string(CONCAT hex_smile
              "3a290a00fa806ef8fa836e616d654373616d6583706f7274240db6fb"
              "fa836e616d65466368616e67656483706f7274240db8fbf9fb")
string(CONCAT hex_toml
              "6e203d205b7b206e616d65203d202273616d65222c20706f7274203d"
              "20343433207d2c207b206e616d65203d20226368616e676564222c20"
              "706f7274203d20343434207d5d0a")
string(CONCAT hex_tsv
              "6e616d6509706f72740d0a73616d65093434330d0a6368616e676564"
              "093434340d0a")
string(CONCAT hex_ubjson
              "7b69016e5b7b69046e616d6553690473616d656904706f72744901bb"
              "7d7b69046e616d655369076368616e6765646904706f72744901bc7d"
              "5d7d")
string(CONCAT hex_xml
              "3c636f6e6669673e0a20203c6e3e0a202020203c6e616d653e73616d"
              "653c2f6e616d653e0a202020203c706f72743e3434333c2f706f7274"
              "3e0a20203c2f6e3e0a20203c6e3e0a202020203c6e616d653e636861"
              "6e6765643c2f6e616d653e0a202020203c706f72743e3434343c2f70"
              "6f72743e0a20203c2f6e3e0a3c2f636f6e6669673e0a")
string(CONCAT hex_yaml
              "226e223a0a20202d0a202020206e616d653a202273616d65220a2020"
              "2020706f72743a203434330a20202d0a202020206e616d653a202263"
              "68616e676564220a20202020706f72743a203434340a")
foreach(format IN LISTS written)
  if(NOT DEFINED hex_${format})
    message(FATAL_ERROR "'${format}' is written and has no line here")
  endif()
  set(name --name n)
  if(format STREQUAL "tsv" OR format STREQUAL "jsonl")
    set(name)
  endif()
  execute_process(
    COMMAND "${QUERY}" "${ROWS}" ${REG} --format ${format} ${name}
    OUTPUT_FILE "${WORK}/rows.out"
    RESULT_VARIABLE rc)
  file(READ "${WORK}/rows.out" got HEX)
  if(NOT rc EQUAL 0 OR NOT got STREQUAL "${hex_${format}}")
    message(FATAL_ERROR "${format}: exit ${rc}, and the rows are\n${got}")
  endif()
endforeach()
file(REMOVE "${WORK}/rows.out")

q_run(no_list 2 "${ROWS}" ${REG} --format ini)
expect(no_list "${q_err}" "ini has no list of tables|'ini' is no format")
q_refused(name_csv "--name: a csv file has no name for its rows" "${ROWS}"
          ${REG} --format csv --name n)
q_refused(name_table "--name: a table has no name for its rows" "${ROWS}"
          ${REG} --name n)
set(ALL "SELECT name, port FROM registrations ORDER BY name")
set(NONE "SELECT name FROM registrations WHERE port = 1")
if("yaml" IN_LIST written)
  q_refused(twice "two columns are named 'name', which yaml cannot hold"
            "SELECT name, port AS name FROM registrations" ${REG} --format yaml)
  q_run(null 0 "${ALL}" ${REG} --format yaml)
  expect(null "${q_out}" "name: \"unreported\"\n  port: null\n$")
  q_run(empty 0 "${NONE}" ${REG} --format yaml)
  expect(empty "${q_out}" "^\\[\\]\n$")
endif()
if("tsv" IN_LIST written)
  q_refused(name_tsv "--name: a tsv file has no name for its rows" "${ROWS}"
            ${REG} --format tsv --name n)
  q_run(empty_tsv 0 "${NONE}" ${REG} --format tsv)
  expect(empty_tsv "${q_out}" "^name\r?\n$")
endif()
if("toml" IN_LIST written)
  q_refused(top "toml has no list at its top: give its key with --name"
            "${ROWS}" ${REG} --format toml)
  q_refused(null "row 3, column 'port' is NULL, which toml cannot hold"
            "${ALL}" ${REG} --format toml --name n)
endif()
if("xml" IN_LIST written)
  q_refused(xml_none "xml cannot hold a list of 0" "${NONE}" ${REG} --format
            xml --name n)
  q_refused(xml_one "xml cannot hold a list of 1" "${ROWS} LIMIT 1" ${REG}
            --format xml --name n)
endif()

# Standard output that takes nothing is said, for each format, by a result longer than
# the stream's buffer: its write fails at once and leaves the last flush nothing to do.
if(CMAKE_HOST_UNIX AND EXISTS "/dev/full")
  string(REPEAT "x" 9000 LONG)
  foreach(format IN LISTS written ITEMS table csv)
    set(name --name n)
    if(format MATCHES "^(table|csv|tsv|jsonl)$")
      set(name)
    endif()
    execute_process(
      COMMAND "${QUERY}" "SELECT '${LONG}' AS x FROM registrations" ${REG}
              --format ${format} ${name}
      OUTPUT_FILE /dev/full
      ERROR_VARIABLE err
      RESULT_VARIABLE rc)
    if(NOT rc EQUAL 2 OR NOT "${err}" MATCHES "cannot write the result")
      message(FATAL_ERROR "${format} to a full disk: exit ${rc}\n${err}")
    endif()
  endforeach()
endif()
file(REMOVE "${DB}")

# A table that is opened in several places is one: no row of it is lost.
if(TOML)
  file(WRITE "${WORK}/apart.toml"
       "[s.a]\nn = 1\n[t]\nz = 1\n[s.b]\nn = 2\n[t.u.v]\nn = 5\n[s.a.x]\ny = 1\n[s.c]\nn = 3\n")
  q_run(apart 0 "SELECT n FROM s" --source "s=apart.toml#s" --format csv)
  expect(apart "${q_out}" "^n\r?\n1\r?\n2\r?\n3\r?\n$")
  q_run(apart_nodes 0 "SELECT path FROM s" --source "s=apart.toml" --format json)
  string(REGEX REPLACE "[^a-z0-9.,]" "" paths "${q_out}")
  string(REPLACE "path" "" paths "${paths}")
  if(NOT paths STREQUAL
     ",s,s.a,s.a.n,s.a.x,s.a.x.y,s.b,s.b.n,s.c,s.c.n,t,t.z,t.u,t.u.v,t.u.v.n")
    message(FATAL_ERROR "apart: ${paths}\n${q_out}")
  endif()
endif()
