# Y-44 (D-246): portable replay. The standard names and source() give the
# same rows; --emit-sql standard, replayed through its binding manifest on a
# second in-memory SQLite (query_replay), gives the rows the tool gives;
# then the edges of the node view, the refusals, the source() policy and the
# budget flags.
#
# Run with -DQUERY=<configforge-query> -DMAKE_DB=<query_make_db>
# -DREPLAY=<query_replay> -DWORK=<a directory of its own> and -DYAML, -DTOML,
# -DCBOR, -DJSON_READER as built.
if(NOT YAML OR NOT JSON_READER)
  message("skipped: query.replay needs the yaml and json readers")
  return()
endif()

file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}/in" "${WORK}/out")
get_filename_component(WORK "${WORK}" REALPATH)
# The tool runs in IN: the directory source() is bound to. OUT is beside it.
set(IN "${WORK}/in")
set(OUT "${WORK}/out")
set(DATA "${CMAKE_CURRENT_LIST_DIR}/data")

foreach(
  f
  services.yaml
  services.toml
  services.cbor
  shapes.yaml
  big.yaml)
  configure_file("${DATA}/${f}" "${IN}/${f}" COPYONLY)
endforeach()
foreach(db inventory types)
  execute_process(COMMAND "${MAKE_DB}" "${DATA}/${db}.sql" "${IN}/${db}.db"
                  RESULT_VARIABLE made)
  if(NOT made EQUAL 0)
    message(FATAL_ERROR "the ${db} database was not made")
  endif()
endforeach()

# q_run(<name> <expected-exit> <arg>...): sets q_out and q_err.
function(q_run name expected)
  execute_process(
    COMMAND "${QUERY}" ${ARGN}
    WORKING_DIRECTORY "${IN}"
    TIMEOUT 60
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
  if(NOT "${rc}" STREQUAL "${expected}")
    message(
      FATAL_ERROR "${name}: expected exit ${expected}, got ${rc}\n${out}${err}")
  endif()
  set(q_out
      "${out}"
      PARENT_SCOPE)
  set(q_err
      "${err}"
      PARENT_SCOPE)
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
  set(q_err
      "${q_err}"
      PARENT_SCOPE)
endfunction()

# The statement as a file: SQL holds brackets and quotes CMake would take.
function(refused name pattern sql)
  file(WRITE "${IN}/${name}.sql" "${sql}")
  q_refused(${name} "${pattern}" ${name}.sql ${ARGN})
  set(q_err
      "${q_err}"
      PARENT_SCOPE)
endfunction()

# same(<name> <got> <want>): fails unless the two texts are equal.
function(same name got want)
  if(NOT "${got}" STREQUAL "${want}")
    message(FATAL_ERROR "${name}: got\n${got}\nwanted\n${want}")
  endif()
endfunction()

# expect(<name> <text> <pattern>): fails unless the text matches.
function(expect name text pattern)
  if(NOT "${text}" MATCHES "${pattern}")
    message(FATAL_ERROR "${name}: no match for ${pattern} in\n${text}")
  endif()
endfunction()

# replay(<name> <sql> <source args>...): the rows as JSON in q_rows; the
# export, byte for byte the same on a second run, in q_export; and the export
# replayed through its manifest, which must give q_rows.
function(replay name sql)
  file(WRITE "${IN}/${name}.sql" "${sql}")
  q_run(
    ${name}
    0
    ${name}.sql
    ${ARGN}
    --format
    json)
  set(rows "${q_out}")
  q_run(
    ${name}_export
    0
    ${name}.sql
    ${ARGN}
    --emit-sql
    standard)
  set(export "${q_out}")
  q_run(
    ${name}_again
    0
    ${name}.sql
    ${ARGN}
    --emit-sql
    standard)
  same(${name}_twice "${q_out}" "${export}")
  file(WRITE "${IN}/${name}.json" "${rows}")
  execute_process(
    COMMAND "${QUERY}" ${name}.sql ${ARGN} --emit-sql standard
    WORKING_DIRECTORY "${IN}"
    OUTPUT_FILE "${IN}/${name}.export")
  execute_process(
    COMMAND "${REPLAY}" ${name}.export ${name}.json
    WORKING_DIRECTORY "${IN}"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "${name}: the replay differs\n${out}${err}\n${export}")
  endif()
  set(q_rows
      "${rows}"
      PARENT_SCOPE)
  set(q_export
      "${export}"
      PARENT_SCOPE)
endfunction()

# rows(<name> <object>...): q_rows is the JSON array of these objects.
function(rows name)
  if(ARGC EQUAL 1)
    same(${name} "${q_rows}" "[]\n")
    return()
  endif()
  set(want "[")
  set(sep "\n  ")
  math(EXPR last "${ARGC} - 1")
  foreach(i RANGE 1 ${last} 1)
    string(APPEND want "${sep}{${ARGV${i}}}")
    set(sep ",\n  ")
  endforeach()
  string(APPEND want "\n]\n")
  same(${name} "${q_rows}" "${want}")
endfunction()

set(DOC --source "docs.services=services.yaml#services")
set(INV --source "inventory.registrations=sqlite:inventory.db/registrations")
set(SVC --source "s=services.yaml#services")
set(TYPES --source "t.ports=sqlite:types.db/ports")
set(HOSTS --source "h=shapes.yaml#hosts")

# ---- the standard names and source() give the same rows ----------------
replay(nodes_named "SELECT n.path, n.type, n.value, n.present FROM \
doc.shapes AS n ORDER BY n.path" --source "doc.shapes=shapes.yaml")
set(NAMED "${q_rows}")
replay(nodes_source "SELECT d.path, d.type, d.value, d.present FROM \
source('shapes.yaml') AS d ORDER BY d.path")
same(nodes_source "${q_rows}" "${NAMED}")
replay(nodes_star "SELECT * FROM source('shapes.yaml') ORDER BY path")
same(nodes_star "${q_rows}" "${NAMED}")

# A selector: the node there and all below it.
replay(under_named "SELECT n.path, n.type, n.value FROM services AS n \
WHERE n.path = 'services' OR n.path LIKE 'services[%' ORDER BY n.path" --source
       "services.yaml")
set(NAMED "${q_rows}")
replay(under_source "SELECT d.path, d.type, d.value FROM \
source('services.yaml#services') AS d ORDER BY d.path")
same(under_source "${q_rows}" "${NAMED}")
replay(under_count "SELECT count(*) AS n FROM \
source('services.yaml#services')")
rows(under_count "\"n\": 13")
foreach(lane toml cbor)
  string(TOUPPER ${lane} flag)
  if(${flag})
    replay(under_${lane} "SELECT d.path, d.type, d.value FROM \
source('services.${lane}#services') AS d ORDER BY d.path")
    same(under_${lane} "${q_rows}" "${NAMED}")
  else()
    message("skipped: the ${lane} lane (no reader)")
  endif()
endforeach()
# A source() beside a bound source, and a bound source twice.
replay(beside "SELECT r.name, d.path FROM inventory.registrations AS r \
JOIN source('services.yaml') AS d ON d.value = r.name ORDER BY r.name" ${INV})
rows(beside "\"name\": \"changed\", \"path\": \"services[1].name\""
     "\"name\": \"same\", \"path\": \"services[0].name\""
     "\"name\": \"unreported\", \"path\": \"services[3].name\"")
replay(self "SELECT a.name, b.name AS other FROM s AS a JOIN s AS b ON \
b.name > a.name WHERE a.name = 'same' ORDER BY other" ${SVC})
rows(self "\"name\": \"same\", \"other\": \"unreported\"")

# A LEFT JOIN keeps its NULLs over a source().
replay(left "SELECT r.name, d.path FROM inventory.registrations AS r LEFT \
JOIN source('services.yaml') AS d ON d.value = r.name AND r.port = 443 \
ORDER BY r.name" ${INV})
rows(left "\"name\": \"changed\", \"path\": null"
     "\"name\": \"same\", \"path\": \"services[0].name\""
     "\"name\": \"unreported\", \"path\": null")

# ---- the export itself --------------------------------------------------
# The pilot's statement: the statement, a line of ---, the manifest.
set(PILOT
    "SELECT s.name, s.port AS configured_port, r.port AS \
registered_port FROM docs.services AS s LEFT JOIN inventory.registrations \
AS r ON r.name = s.name WHERE r.name IS NULL OR r.port IS NULL OR r.port <> \
s.port ORDER BY s.name")
replay(pilot "${PILOT}" ${DOC} ${INV})
rows(
  pilot
  "\"name\": \"changed\", \"configured_port\": 443, \"registered_port\": 444"
  "\"name\": \"missing\", \"configured_port\": 443, \
\"registered_port\": null"
  "\"name\": \"unreported\", \"configured_port\": 443, \
\"registered_port\": null")
string(
  CONCAT STATEMENT
         "SELECT \"s\".\"name\" AS \"name\", \"s\".\"port\" AS "
         "\"configured_port\", \"r\".\"port\" AS \"registered_port\" FROM "
         "\"docs\".\"services\" AS \"s\" LEFT JOIN "
         "\"inventory\".\"registrations\" AS \"r\" ON \"r\".\"name\" = "
         "\"s\".\"name\" WHERE \"r\".\"name\" IS NULL OR \"r\".\"port\" IS "
         "NULL OR \"r\".\"port\" <> \"s\".\"port\" ORDER BY \"s\".\"name\" "
         "ASC NULLS FIRST")
set(NP "{\"name\": \"name\", \"type\": \"TEXT\"}, ")
string(APPEND NP "{\"name\": \"port\", \"type\": \"INTEGER\"}")
string(
  CONCAT MANIFEST
         "{\"relations\": [{\"name\": \"services\", \"schema\": \"docs\", "
         "\"adapter\": \"yaml-records\", \"profile\": null, \"locator\": "
         "\"services.yaml\", \"selector\": \"services\", \"columns\": "
         "[${NP}]}, {\"name\": \"registrations\", \"schema\": \"inventory\", "
         "\"adapter\": \"sqlite\", \"profile\": null, \"locator\": "
         "\"inventory.db\", \"selector\": \"registrations\", \"columns\": "
         "[${NP}]}], \"parameters\": []}")
same(pilot_export "${q_export}" "${STATEMENT}\n---\n${MANIFEST}\n")
# The plan written as SQL is read back as the same plan.
file(WRITE "${IN}/again.sql" "${STATEMENT}")
q_run(
  fixed_point
  0
  again.sql
  ${DOC}
  ${INV}
  --emit-sql
  standard)
same(fixed_point "${q_out}" "${q_export}")
if("${q_export}" MATCHES "LIMIT")
  message(FATAL_ERROR "the export spells LIMIT")
endif()

# source(), lowered to a named relation: the alias, and LIMIT as FETCH.
replay(lowered "SELECT d.path, d.value FROM source('services.yaml#services') \
AS d WHERE d.type = 'int' ORDER BY d.path LIMIT 2")
rows(lowered "\"path\": \"services[0].port\", \"value\": 443"
     "\"path\": \"services[1].port\", \"value\": 443")
string(
  CONCAT WANT
         "SELECT \"d\".\"path\" AS \"path\", \"d\".\"value\" AS \"value\" "
         "FROM \"d\" AS \"d\" WHERE \"d\".\"type\" = 'int' ORDER BY "
         "\"d\".\"path\" ASC NULLS FIRST FETCH FIRST 2 ROWS ONLY\n---\n"
         "{\"relations\": [{\"name\": \"d\", \"schema\": null, \"adapter\": "
         "\"yaml-nodes\", \"profile\": null, \"locator\": \"services.yaml\", "
         "\"selector\": \"services\", \"columns\": [{\"name\": \"path\", "
         "\"type\": \"TEXT\"}, {\"name\": \"type\", \"type\": \"TEXT\"}, "
         "{\"name\": \"value\", \"type\": \"\"}, {\"name\": \"present\", "
         "\"type\": \"INTEGER\"}]}], \"parameters\": []}\n")
same(lowered_export "${q_export}" "${WANT}")

# Without an alias, source_1, source_2 in order of appearance.
replay(numbered "SELECT count(*) AS n FROM \
source('services.yaml#services[0]'), source('services.yaml#services[1]')")
rows(numbered "\"n\": 9")
set(WANT "SELECT count\\(\\*\\) AS \"n\" FROM \"source_1\" AS \"source_1\", ")
string(APPEND WANT "\"source_2\" AS \"source_2\"\n---\n")
if(NOT "${q_export}" MATCHES "^${WANT}")
  message(FATAL_ERROR "numbered: not source_1 and source_2:\n${q_export}")
endif()
# A bound source already has the name: the next number.
replay(taken "SELECT count(*) AS n FROM source_1, source('shapes.yaml#items')"
       --source "source_1=services.yaml#services")
rows(taken "\"n\": 12")
if(NOT "${q_export}" MATCHES "\"source_2\" AS \"source_2\"")
  message(FATAL_ERROR "taken: the name of a bound source was reused:\n\
${q_export}")
endif()

# SQLite keeps sqlite_ names for itself, as tables and not as aliases.
replay(kept_name "SELECT count(*) AS n FROM source('shapes.yaml#items') \
AS sqlite_status" --source "source_1=services.yaml#services")
rows(kept_name "\"n\": 3")
if(NOT "${q_export}" MATCHES "\"source_1\" AS \"sqlite_status\"")
  message(FATAL_ERROR "kept_name: the table has SQLite's name:\n${q_export}")
endif()

# ---- the portable subset, each replayed ----------------------------------
replay(ranges "SELECT r.name FROM inventory.registrations AS r WHERE r.port \
BETWEEN 443 AND 443 OR r.port IN (444, -1) ORDER BY r.name DESC" ${INV})
rows(ranges "\"name\": \"same\"" "\"name\": \"changed\"")
replay(negated "SELECT name FROM inventory.registrations WHERE NOT (port = \
443 OR port IS NULL) AND name NOT IN ('same') AND port NOT BETWEEN 1 AND 2 \
AND name NOT LIKE 'z%' AND port IS NOT NULL" ${INV})
rows(negated "\"name\": \"changed\"")
replay(
  grouped
  "SELECT r.port, count(*) AS n, min(r.name) AS low, \
max(r.name) AS high, sum(r.port) AS total, avg(r.port) AS mean FROM \
inventory.registrations AS r GROUP BY r.port HAVING count(*) >= 1 \
ORDER BY r.port"
  ${INV})
rows(
  grouped
  "\"port\": null, \"n\": 1, \"low\": \"unreported\", \"high\": \
\"unreported\", \"total\": null, \"mean\": null"
  "\"port\": 443, \"n\": 1, \"low\": \"same\", \"high\": \"same\", \
\"total\": 443, \"mean\": 443.0"
  "\"port\": 444, \"n\": 1, \"low\": \"changed\", \"high\": \"changed\", \
\"total\": 444, \"mean\": 444.0")
replay(counts "SELECT count(port) AS some, count(*) AS every FROM \
inventory.registrations" ${INV})
rows(counts "\"some\": 2, \"every\": 3")
# One group with no GROUP BY, whose only aggregate is not a result: one row,
# over no rows as well, or none.
replay(having_alone "SELECT 1 AS ok, 'a' AS b FROM inventory.registrations \
HAVING count(*) > 0" ${INV})
rows(having_alone "\"ok\": 1, \"b\": \"a\"")
replay(having_none "SELECT 1 AS ok FROM inventory.registrations \
WHERE port = 1 HAVING count(*) > 0" ${INV})
rows(having_none)
replay(order_alone "SELECT 'x' AS ok FROM inventory.registrations \
WHERE port = 1 ORDER BY count(*)" ${INV})
rows(order_alone "\"ok\": \"x\"")
replay(inner "SELECT s.name FROM docs.services s INNER JOIN \
inventory.registrations r ON r.name = s.name AND r.port = s.port" ${DOC} ${INV})
rows(inner "\"name\": \"same\"")
replay(nulls_last "SELECT name, port AS p FROM inventory.registrations \
ORDER BY p ASC NULLS LAST" ${INV})
rows(nulls_last "\"name\": \"same\", \"p\": 443"
     "\"name\": \"changed\", \"p\": 444"
     "\"name\": \"unreported\", \"p\": null")
string(REPEAT "'x', " 20000 MANY)
file(WRITE "${IN}/many_literals.sql"
     "SELECT name FROM s WHERE name IN (${MANY}'same')")
q_run(
  many_literals
  0
  many_literals.sql
  ${SVC}
  --format
  csv)
expect(many_literals "${q_out}" "^name\r?\nsame\r?\n$")
replay(names "select NAME, \"port\", count(*) from S group by name, PORT \
order by Name fetch first 1 row only" ${SVC})
rows(names "\"name\": \"changed\", \"port\": 443, \"count(*)\": 1")

# FETCH FIRST 2 ROWS ONLY and LIMIT 2 are one plan; only the first is
# written.
set(ORDERED "SELECT name AS who, port FROM inventory.registrations ORDER BY \
port DESC, who")
replay(fetch "${ORDERED} FETCH FIRST 2 ROWS ONLY" ${INV})
set(FETCHED "${q_rows}")
set(EXPORTED "${q_export}")
rows(fetch "\"who\": \"changed\", \"port\": 444"
     "\"who\": \"same\", \"port\": 443")
replay(limit "${ORDERED} LIMIT 2" ${INV})
same(limit "${q_rows}" "${FETCHED}")
same(limit_export "${q_export}" "${EXPORTED}")

# LIKE is the standard's: it compares case, and has an escape only when told.
replay(like_case "SELECT name FROM h WHERE name LIKE 'b'" ${HOSTS})
rows(like_case)
replay(like "SELECT name FROM h WHERE name LIKE 'B' OR label LIKE '4_3' \
ORDER BY name" ${HOSTS})
rows(like "\"name\": \"B\"" "\"name\": \"a\"")
replay(like_one "SELECT name FROM h WHERE label LIKE 'a_b'" ${HOSTS})
rows(like_one "\"name\": \"B\"")
replay(like_escape "SELECT name FROM h WHERE label LIKE 'a!_b' ESCAPE '!'"
       ${HOSTS})
rows(like_escape)
replay(like_escape_wide "SELECT name FROM h WHERE label LIKE 'aé_b' ESCAPE 'é'"
       ${HOSTS})
rows(like_escape_wide)

# A quoted name keeps its spaces and quotes, a literal its quote.
replay(quoted_names "SELECT \"two words\" AS \"a \"\"b\"\"\" FROM t.ports \
WHERE \"two words\" = 'it''s'" ${TYPES})
rows(quoted_names "\"a \\\"b\\\"\": \"it's\"")
# A literal may hold a line of "---": the manifest follows the last one.
replay(dashes "SELECT name FROM s WHERE name <> 'x\n---\ny' AND name = 'same'"
       ${SVC})
rows(dashes "\"name\": \"same\"")
# A source() whose alias is a bound source's name is exported under another.
replay(shadow "SELECT count(*) AS n FROM s AS x, source('shapes.yaml#items') \
AS s" ${SVC})
rows(shadow "\"n\": 12")
if(NOT "${q_export}" MATCHES "\"source_1\" AS \"s\"")
  message(FATAL_ERROR "shadow: the alias took a bound source's name:\n\
${q_export}")
endif()

# One name in two schemas needs no alias: the schema says which. Exported,
# the second has a name of its own, and "main" is said where the bare name
# would be the other's.
set(TWO --source "main.c=services.yaml" --source "temp.c=shapes.yaml")
replay(two_main "SELECT m.path AS p, count(*) AS n FROM main.c AS m \
JOIN temp.c AS t ON m.path = '' AND t.path = '' GROUP BY m.path" ${TWO})
rows(two_main "\"p\": \"\", \"n\": 1")
replay(two_only "SELECT count(*) AS n FROM main.c AS m WHERE m.path LIKE \
'services%' AND m.path IN ('services', 'x') OR m.path = 'no'" ${TWO})
rows(two_only "\"n\": 1")
replay(two_first "SELECT count(m.path) AS n, count(t.path) AS k FROM main.c \
AS m LEFT JOIN temp.c AS t ON m.path = t.path WHERE m.path = 'services'" ${TWO})
rows(two_first "\"n\": 1, \"k\": 0")
if(NOT "${q_export}" MATCHES "FROM \"main\"\\.\"c\" AS \"m\"")
  message(FATAL_ERROR "two_first: the export's c could be temp's:\n${q_export}")
endif()
set(TWO --source "l.c=services.yaml" --source "r.c=shapes.yaml")
replay(two_schemas "SELECT l.c.path FROM l.c JOIN r.c ON l.c.path = r.c.path \
ORDER BY r.c.path" ${TWO})
rows(two_schemas "\"path\": \"\"")
if(NOT "${q_export}" MATCHES "JOIN \"r\"\\.\"c\" AS \"c_2\"")
  message(FATAL_ERROR "two_schemas: the second is not c_2:\n${q_export}")
endif()

# A schema's name has no case, as SQLite's has none: one schema for two
# spellings, one table for two of its names, and main is main.
set(CASES --source "Cfg.x=services.yaml" --source "cfg.y=shapes.yaml")
replay(two_spellings "SELECT count(*) AS n FROM cfg.x AS x JOIN Cfg.y AS y \
ON x.path = '' AND y.path = ''" ${CASES})
rows(two_spellings "\"n\": 1")
replay(main_upper "SELECT count(*) AS n FROM c WHERE path = ''" --source
       "MAIN.c=services.yaml")
rows(main_upper "\"n\": 1")
q_run(one_twice 2 "SELECT 1 FROM cfg.x" --source "Cfg.x=services.yaml" --source
      "cfg.X=shapes.yaml")
if(NOT "${q_err}" MATCHES "two sources are named cfg.X")
  message(FATAL_ERROR "one_twice: not refused by name:\n${q_err}")
endif()

# ---- absent and null; text and number ------------------------------------
# The first host's note is null: a row. The second has none: no row.
replay(absent "SELECT d.path, d.type, d.value, d.present FROM \
source('shapes.yaml#hosts') AS d WHERE d.path LIKE 'hosts%.note' \
ORDER BY d.path")
rows(absent "\"path\": \"hosts[0].note\", \"type\": \"null\", \
\"value\": null, \"present\": 1")
# A record has one column for both, NULL; text orders by its bytes.
replay(no_note "SELECT name FROM h WHERE note IS NULL ORDER BY name" ${HOSTS})
rows(no_note "\"name\": \"B\"" "\"name\": \"a\"")

# The coordinator's affinity rule: a column declared INTEGER compares a text
# literal as a number, a TEXT column a number as text; a column with no type
# compares each value as it is held, and text is never a number there.
replay(int_column "SELECT id FROM t.ports WHERE as_int = '443'" ${TYPES})
rows(int_column "\"id\": 1")
replay(text_column "SELECT id FROM t.ports WHERE as_text = 443" ${TYPES})
rows(text_column "\"id\": 1")
replay(loose_number "SELECT id FROM t.ports WHERE loose = 443" ${TYPES})
rows(loose_number "\"id\": 2")
replay(loose_text "SELECT id FROM t.ports WHERE loose = '443'" ${TYPES})
rows(loose_text "\"id\": 1")
replay(node_text "SELECT path FROM source('shapes.yaml') WHERE value = '443'")
rows(node_text "\"path\": \"hosts[0].label\"")
replay(node_number "SELECT path FROM source('shapes.yaml') WHERE value = 443")
rows(node_number "\"path\": \"hosts[0].port\"")

# ---- the node view's edges -------------------------------------------------
refused(unmappable "past 64 bits at 'services\\[0\\]\\.port'"
        "SELECT path FROM source('big.yaml')")
replay(containers "SELECT path, type, value FROM source('shapes.yaml') WHERE \
path IN ('empty_table', 'empty_array', 'nested', 'nested.inner') \
ORDER BY path")
rows(
  containers
  "\"path\": \"empty_array\", \"type\": \"array\", \"value\": null"
  "\"path\": \"empty_table\", \"type\": \"table\", \"value\": null"
  "\"path\": \"nested\", \"type\": \"table\", \"value\": null"
  "\"path\": \"nested.inner\", \"type\": \"table\", \"value\": null")
replay(childless "SELECT count(*) AS n FROM source('shapes.yaml') WHERE path \
LIKE 'empty%'")
rows(childless "\"n\": 2")
replay(indices "SELECT path, value FROM source('shapes.yaml') WHERE path IN \
('items[0]', 'items[1]') ORDER BY path")
rows(indices "\"path\": \"items[0]\", \"value\": \"first\""
     "\"path\": \"items[1]\", \"value\": \"second\"")
replay(quoted "SELECT path, value FROM source('shapes.yaml') WHERE path IN \
('\"a.b\"', 'a.b', '\"with space\"') ORDER BY path")
rows(quoted "\"path\": \"\\\"a.b\\\"\", \"value\": \"dotted\""
     "\"path\": \"\\\"with space\\\"\", \"value\": \"spaced\""
     "\"path\": \"a.b\", \"value\": \"nested\"")

# The files of a pattern are bound again from the manifest's locator.
replay(files "SELECT file, path FROM t WHERE type = 'table' ORDER BY file, path"
       --source "t=s*s.yaml")

# ---- --source: names, lists -------------------------------------------------
q_refused(
  collision
  "two sources are named main.a: 'services.yaml' and 'shapes.yaml'"
  "SELECT 1"
  --source
  "a=services.yaml,a=shapes.yaml")
refused(
  aliases "two relations are named 's'"
  "SELECT 1 FROM source('services.yaml') AS s, source('shapes.yaml') AS s")
refused(
  which_schema "ambiguous column 'c.path'"
  "SELECT c.path FROM l.c JOIN r.c ON l.c.path = r.c.path" ${TWO})
refused(
  ambiguous
  "ambiguous column 'name'"
  "SELECT name FROM docs.services, inventory.registrations"
  ${DOC}
  ${INV})
set(LIST_SQL "${IN}/list.sql")
file(WRITE "${LIST_SQL}" "${PILOT}")
set(docs "docs.services=services.yaml#services")
set(registered "inventory.registrations=sqlite:inventory.db/registrations")
q_run(
  one_list
  0
  list.sql
  --source
  "${docs},${registered}")
set(ONE "${q_out}")
q_run(
  two_flags
  0
  list.sql
  --source
  "${docs}"
  --source
  "${registered}")
same(two_flags "${q_out}" "${ONE}")
q_run(
  mixed
  0
  list.sql
  --source
  "${docs},x=shapes.yaml"
  --source
  "${registered}")
same(mixed "${q_out}" "${ONE}")
configure_file("${DATA}/services.yaml" "${IN}/a,b.yaml" COPYONLY)
q_run(
  comma
  0
  "SELECT count(*) AS n FROM \"a,b\""
  --source
  "a\\,b.yaml#services"
  --format
  csv)
expect(comma "${q_out}" "^n\r?\n4\r?\n$")
q_refused(
  comma_split
  "cannot open 'a'|no reader in this build reads 'a'"
  "SELECT 1"
  --source
  "a,b.yaml")
q_refused(
  empty_entry
  "an empty --source entry"
  "SELECT 1"
  --source
  "services.yaml,,shapes.yaml")
q_refused(
  empty_tail
  "an empty --source entry"
  "SELECT 1"
  --source
  "services.yaml,")

# ---- texts --------------------------------------------------------------
file(
  WRITE "${IN}/texts.json"
  "{\"t\":[{\"n\":\"web-prod\",\"u\":\"https://web.example:8080/a\",\"p\":80},"
  "{\"n\":\" db-test \",\"u\":\"https://dç.example/b\",\"p\":5432}]}")
set(TXT --source "t=texts.json#t")
replay(
  text_all
  "SELECT upper(n) AS a, lower('ABC') AS b, trim(n) AS c, replace(n, '-', '_') AS d,
 substr(u, 9) AS e, substr(u, 9, 2) AS f, length(u) AS g, n || ':' || p AS h
 FROM t ORDER BY length(trim(n)) DESC, p"
  ${TXT})
rows(
  text_all
  "\"a\": \"WEB-PROD\", \"b\": \"abc\", \"c\": \"web-prod\", \"d\": \"web_prod\", \"e\": \"web.example:8080/a\", \"f\": \"we\", \"g\": 26, \"h\": \"web-prod:80\""
  "\"a\": \" DB-TEST \", \"b\": \"abc\", \"c\": \"db-test\", \"d\": \" db_test \", \"e\": \"dç.example/b\", \"f\": \"dç\", \"g\": 20, \"h\": \" db-test :5432\""
)
# In a condition, a join of tables, a pattern, HAVING and an aggregate.
replay(
  text_where
  "SELECT max(upper(a.n)) AS m, upper(min(a.n)) AS l FROM t a
 JOIN t b ON trim(a.n) = trim(b.n) AND a.n LIKE '%' || 'prod'
 WHERE lower(a.n) IN ('x', 'web' || '-prod') AND length(a.n) BETWEEN 1 AND length(a.u)
 GROUP BY a.p HAVING length(max(a.n)) = 8"
  ${TXT})
rows(text_where "\"m\": \"WEB-PROD\", \"l\": \"WEB-PROD\"")
# A column may still have a function's name.
file(WRITE "${IN}/named.json" "{\"t\":[{\"length\":\"x\",\"replace\":1}]}")
replay(text_named "SELECT length, replace, length(length) AS n FROM t" --source
       "t=named.json#t")
rows(text_named "\"length\": \"x\", \"replace\": 1, \"n\": 1")

# ---- what the subset does not have --------------------------------------
set(OUTSIDE "outside the portable subset")
refused(window "window function.*${OUTSIDE}" "SELECT count(*) OVER () FROM s"
        ${SVC})
refused(recursive "WITH.*${OUTSIDE}"
        "WITH RECURSIVE t(n) AS (SELECT 1) SELECT n FROM t" ${SVC})
refused(function "function 'printf' is not allowed"
        "SELECT printf('%d', 1) FROM s" ${SVC})
if(NOT "${q_err}" MATCHES
   "at line 1, column 8\n  SELECT printf\\('%d', 1\\) FROM s\n         \\^\n")
  message(FATAL_ERROR "function: no pointer to the token:\n${q_err}")
endif()
refused(pointer "no such column 'nme' at line 2, column 3\n    nme\n    \\^"
        "SELECT\n  nme\nFROM s" ${SVC})
# A file with Windows' line ends: the line is shown without its "\r".
refused(pointer_crlf "no such column 'nme' at line 2, column 3\n    nme\n    \\^"
        "SELECT\r\n  nme\r\nFROM s" ${SVC})
foreach(
  f
  coalesce
  printf
  ltrim
  abs
  hex)
  refused(scalar_${f} "function '${f}' is not allowed.*${OUTSIDE}"
          "SELECT ${f}(name) FROM s" ${SVC})
endforeach()
refused(distinct "${OUTSIDE}" "SELECT DISTINCT name FROM s" ${SVC})
refused(all_word "${OUTSIDE}" "SELECT ALL name FROM s" ${SVC})
refused(arithmetic "${OUTSIDE}" "SELECT port + 1 FROM s" ${SVC})
refused(minus "${OUTSIDE}" "SELECT port - 1 FROM s" ${SVC})
refused(join_nothing "a value is expected" "SELECT name || FROM s" ${SVC})
refused(join_condition "a value is expected here, not a condition"
        "SELECT name || (port = 1) FROM s" ${SVC})
refused(join_sum "arithmetic is ${OUTSIDE}" "SELECT name || port + 1 FROM s"
        ${SVC})
refused(text_none "it is written upper.text." "SELECT upper() FROM s" ${SVC})
refused(text_two "it is written trim.text." "SELECT trim(name, 'a') FROM s"
        ${SVC})
refused(text_replace "it is written replace.text, old, new."
        "SELECT replace(name, 'a') FROM s" ${SVC})
refused(text_substr "it is written substr.text, start.*count"
        "SELECT substr(name, 1, 2, 3) FROM s" ${SVC})
refused(text_star "${OUTSIDE}" "SELECT length(*) FROM s" ${SVC})
refused(text_column "no such column 'nme'" "SELECT upper(nme) FROM s" ${SVC})
refused(text_group "GROUP BY" "SELECT upper(name), count(*) FROM s" ${SVC})
refused(text_aggregate "aggregate" "SELECT 1 FROM s WHERE upper(max(name)) = 'A'"
        ${SVC})
# Every replace() makes the text 50 times as long: the statement stops at
# SQLite's heap of 64 MiB and not at the machine's memory.
string(REPEAT "a" 50 FIFTY)
set(GROWN "name")
foreach(i RANGE 1 12)
  set(GROWN "replace(${GROWN}, 'a', '${FIFTY}')")
endforeach()
refused(text_grown "out of memory|too big" "SELECT length(${GROWN}) FROM s" ${SVC})
refused(double_equal "${OUTSIDE}" "SELECT name FROM s WHERE port == 443" ${SVC})
refused(from_select "${OUTSIDE}" "SELECT name FROM (SELECT name FROM s) t"
        ${SVC})
refused(in_select "${OUTSIDE}"
        "SELECT name FROM s WHERE port IN (SELECT port FROM s)" ${SVC})
refused(in_empty "${OUTSIDE}" "SELECT name FROM s WHERE port IN ()" ${SVC})
refused(union "${OUTSIDE}" "SELECT name FROM s UNION SELECT name FROM s" ${SVC})
refused(offset "${OUTSIDE}" "SELECT name FROM s ORDER BY name LIMIT 1 OFFSET 1"
        ${SVC})
refused(limit_pair "${OUTSIDE}" "SELECT name FROM s ORDER BY name LIMIT 1, 1"
        ${SVC})
refused(limit_free "needs an ORDER BY" "SELECT name FROM s LIMIT 1" ${SVC})
refused(fetch_free "needs an ORDER BY"
        "SELECT name FROM s FETCH FIRST 1 ROWS ONLY" ${SVC})
refused(limit_minus "integer that is not negative"
        "SELECT name FROM s ORDER BY name LIMIT -1" ${SVC})
refused(right "${OUTSIDE}"
        "SELECT 1 FROM s a RIGHT JOIN s b ON a.name = b.name" ${SVC})
refused(natural "${OUTSIDE}" "SELECT 1 FROM s a NATURAL JOIN s b" ${SVC})
refused(cross "${OUTSIDE}" "SELECT 1 FROM s a CROSS JOIN s b" ${SVC})
refused(using "${OUTSIDE}|needs ON" "SELECT 1 FROM s a JOIN s b USING (name)"
        ${SVC})
refused(late_on "no such column 'c.name'"
        "SELECT 1 FROM s a JOIN s b ON c.name = b.name JOIN s c ON 1 = 1"
        ${SVC})
refused(comma_on "no such column 'a.name'"
        "SELECT 1 FROM s a, s b LEFT JOIN s c ON c.name = a.name" ${SVC})
refused(case "${OUTSIDE}" "SELECT CASE WHEN 1 = 1 THEN 2 END FROM s" ${SVC})
refused(truth "a condition" "SELECT name FROM s WHERE port" ${SVC})
refused(boolean "a value" "SELECT port = 443 FROM s" ${SVC})
refused(literal_true "${OUTSIDE}|no such column"
        "SELECT name FROM s WHERE port = TRUE" ${SVC})
refused(alias_where "no such column 'p'" "SELECT port AS p FROM s WHERE p = 1"
        ${SVC})
refused(bare_column "GROUP BY" "SELECT name, count(*) FROM s" ${SVC})
refused(bare_order "GROUP BY" "SELECT port FROM s GROUP BY port ORDER BY name"
        ${SVC})
refused(positional "a sort key" "SELECT name FROM s ORDER BY 1" ${SVC})
refused(nested_aggregate "aggregate" "SELECT max(count(*)) FROM s" ${SVC})
refused(where_aggregate "aggregate" "SELECT 1 FROM s WHERE count(*) > 1" ${SVC})
refused(two_arguments "one argument|${OUTSIDE}" "SELECT max(port, 1) FROM s"
        ${SVC})
refused(star_sum "${OUTSIDE}" "SELECT sum(*) FROM s" ${SVC})
refused(parameter "parameter" "SELECT name FROM s WHERE port = ?1" ${SVC})
refused(named_parameter "parameter" "SELECT name FROM s WHERE port = :p" ${SVC})
refused(source_parameter "parameter" "SELECT 1 FROM source(?)")
refused(source_column "string literal" "SELECT 1 FROM s, source(s.name)" ${SVC})
refused(backtick "${OUTSIDE}" "SELECT `name` FROM s" ${SVC})
refused(hex "${OUTSIDE}" "SELECT name FROM s WHERE port = 0x1bb" ${SVC})
refused(huge "past 64 bits"
        "SELECT name FROM s WHERE port = 99999999999999999999" ${SVC})
refused(rowid "no such column 'rowid'" "SELECT rowid FROM s" ${SVC})
refused(master "no such table" "SELECT name FROM sqlite_master" ${SVC})
refused(pragma_table "${OUTSIDE}|no such table|not allowed"
        "SELECT * FROM pragma_table_info('s')" ${SVC})
string(REPEAT "(" 300 OPEN)
string(REPEAT ")" 300 CLOSE)
refused(deep "nested too deeply" "SELECT ${OPEN}1${CLOSE} FROM s" ${SVC})
string(REPEAT "NOT " 300 NOTS)
refused(deep_not "nested too deeply" "SELECT 1 FROM s WHERE ${NOTS}1 = 1"
        ${SVC})
string(REPEAT "count(" 30000 CALLS)
refused(deep_call "nested too deeply" "SELECT ${CALLS}port FROM s" ${SVC})
string(REPEAT "'x', " 60000 MANY)
refused(too_long "tokens, the limit"
        "SELECT name FROM s WHERE name IN (${MANY}'y')" ${SVC})
string(REPEAT "port, " 2001 WIDE)
refused(wide "result columns, the limit" "SELECT ${WIDE}name FROM s" ${SVC})
refused(unterminated "not closed" "SELECT 'x FROM s" ${SVC})
refused(unclosed "not closed" "SELECT 1 /* FROM s" ${SVC})
refused(nothing "no statement" " -- only a comment\n" ${SVC})

# A NUL byte would hide the rest of a statement file.
find_program(PRINTF printf)
if(UNIX AND PRINTF)
  execute_process(COMMAND "${PRINTF}" "SELECT 1 FROM s\\000 garbage"
                  OUTPUT_FILE "${IN}/nul.sql")
  q_refused(nul "NUL byte" nul.sql ${SVC})
endif()

# ---- the statement only reads ------------------------------------------------
refused(insert "not allowed"
        "INSERT INTO inventory.registrations VALUES ('a', 1)" ${INV})
refused(delete "not allowed" "DELETE FROM inventory.registrations" ${INV})
refused(update "UPDATE takes one --source" "UPDATE inventory.registrations SET port = 1"
        ${INV} ${SVC})
refused(drop "not allowed" "DROP TABLE inventory.registrations" ${INV})
refused(attach "not allowed" "ATTACH DATABASE 'x.db' AS x" ${INV})
refused(pragma "not allowed" "PRAGMA case_sensitive_like = OFF" ${INV})
refused(extension "function 'load_extension' is not allowed"
        "SELECT load_extension('x')" ${INV})
refused(
  export_write
  "not allowed"
  "DELETE FROM inventory.registrations"
  ${INV}
  --emit-sql
  standard)
if(EXISTS "${IN}/x.db")
  message(FATAL_ERROR "attach: a database was made")
endif()
q_refused(
  emit_other
  "configforge query"
  "SELECT 1 FROM s"
  ${SVC}
  --emit-sql
  sqlite)
refused(
  emit_no_from
  "no standard spelling"
  "SELECT 1"
  ${SVC}
  --emit-sql
  standard)
# A statement that reads no source needs one all the same.
q_refused(no_source "configforge query <sql-or-file>" "SELECT 1")

# ---- source(): only what it may read ------------------------------------
file(WRITE "${OUT}/secret.yaml" "secret: MARKER-4471\n")
# The binder's refusals, pointing at the locator. The bound source does not
# exist: the refusal comes before anything is opened.
set(NONE --source "n=none.yaml")
refused(absolute "outside the directory.*at line 1, column 25"
        "SELECT path FROM source('${OUT}/secret.yaml')" ${NONE})
refused(climb "'\\.\\.'.*at line"
        "SELECT path FROM source('../out/secret.yaml')" ${NONE})
refused(climb_later "'\\.\\.'.*at line"
        "SELECT path FROM source('a/../../out/secret.yaml')" ${NONE})
refused(http "scheme.*at line"
        "SELECT path FROM source('http://example.invalid/x.yaml')" ${NONE})
refused(file_scheme "scheme.*at line"
        "SELECT path FROM source('file:services.yaml')" ${NONE})
refused(database "source\\(\\) reads documents.*at line"
        "SELECT path FROM source('sqlite:inventory.db/registrations')" ${NONE})
refused(alias_inside "not an alias.*at line"
        "SELECT path FROM source('a=services.yaml')" ${NONE})
refused(no_locator "locator.*at line" "SELECT path FROM source('')" ${NONE})
refused(
  absolute_export
  "outside the directory"
  "SELECT path FROM source('${OUT}/secret.yaml')"
  --emit-sql
  standard)
# Inside the directory, an absolute path is the file it names.
replay(inside "SELECT count(*) AS n FROM source('${IN}/services.yaml')")
rows(inside "\"n\": 14")
refused(missing "cannot open 'none.yaml'" "SELECT 1 FROM source('none.yaml')")
file(MAKE_DIRECTORY "${IN}/folder.yaml")
refused(folder "not a file" "SELECT 1 FROM source('folder.yaml')")

# The provider's refusals: a name inside the directory that is a link out of
# it. A FIFO would hold anything that opened it, and the run would not end.
file(CREATE_LINK "${OUT}/secret.yaml" "${IN}/link.yaml" SYMBOLIC RESULT linked)
if(linked EQUAL 0)
  file(CREATE_LINK "${OUT}" "${IN}/linked" SYMBOLIC)
  file(CREATE_LINK "services.yaml" "${IN}/near.yaml" SYMBOLIC)
  refused(link "outside the directory" "SELECT value FROM source('link.yaml')")
  if("${q_err}" MATCHES "at line|MARKER")
    message(FATAL_ERROR "link: not the provider's refusal:\n${q_err}")
  endif()
  refused(link_folder "outside the directory"
          "SELECT value FROM source('linked/secret.yaml')")
  refused(
    link_export
    "outside the directory"
    "SELECT value FROM source('link.yaml')"
    --emit-sql
    standard)
  replay(link_near "SELECT count(*) AS n FROM source('near.yaml')")
  rows(link_near "\"n\": 14")
  find_program(MKFIFO mkfifo)
  if(UNIX AND MKFIFO)
    execute_process(COMMAND "${MKFIFO}" "${OUT}/pipe.yaml")
    file(CREATE_LINK "${OUT}/pipe.yaml" "${IN}/pipe.yaml" SYMBOLIC)
    refused(pipe_link "outside the directory"
            "SELECT value FROM source('pipe.yaml')")
    refused(pipe "outside the directory.*at line"
            "SELECT value FROM source('${OUT}/pipe.yaml')")
    execute_process(COMMAND "${MKFIFO}" "${IN}/own.yaml")
    refused(pipe_inside "not a file" "SELECT value FROM source('own.yaml')")
    file(REMOVE "${IN}/pipe.yaml" "${OUT}/pipe.yaml" "${IN}/own.yaml")
  else()
    message("skipped: no FIFO here")
  endif()
else()
  message("skipped: no symbolic link here (${linked})")
endif()

# ---- the budget flags: each only lowers a limit ---------------------------
set(ORDERED "SELECT name FROM s ORDER BY name")
q_run(
  rows_all
  0
  "${ORDERED}"
  ${SVC}
  --max-rows
  4
  --format
  csv)
string(CONCAT ALL "^name\r?\nchanged\r?\nmissing\r?\nsame\r?\n"
              "unreported\r?\n$")
expect(rows_all "${q_out}" "${ALL}")
q_refused(
  rows_over
  "more than 3 rows, the limit"
  "${ORDERED}"
  ${SVC}
  --max-rows
  3)
q_refused(
  rows_none
  "more than 0 rows, the limit"
  "${ORDERED}"
  ${SVC}
  --max-rows
  0)
q_run(
  flags_at_top
  0
  "${ORDERED}"
  ${SVC}
  --max-rows
  10000
  --max-input-bytes
  16777216
  --timeout-ms
  10000)
foreach(
  flag
  "--max-rows;10001"
  "--max-input-bytes;16777217"
  "--timeout-ms;10001"
  "--max-rows;-1"
  "--max-input-bytes;-1"
  "--timeout-ms;-1"
  "--max-rows;+1"
  "--max-rows;1.5"
  "--timeout-ms;x"
  "--max-rows;99999999999999999999999")
  list(GET flag 0 option)
  list(GET flag 1 value)
  q_refused(
    flag_${option}_${value}
    "${option}: '.*' is not .*limit"
    "${ORDERED}"
    ${SVC}
    ${option}
    ${value})
endforeach()
file(SIZE "${IN}/services.yaml" BYTES)
math(EXPR UNDER "${BYTES} - 1")
q_run(
  input_at
  0
  "${ORDERED}"
  ${SVC}
  --max-input-bytes
  ${BYTES})
q_refused(
  input_over
  "over the limit of a source"
  "${ORDERED}"
  ${SVC}
  --max-input-bytes
  ${UNDER})
refused(
  input_source
  "over the limit of a source"
  "SELECT path FROM source('services.yaml')"
  --max-input-bytes
  ${UNDER})
# The help, asked for.
q_run(help 0 --help)
expect(help "${q_out}" "^ConfigForge query")
# A table's input is the bytes of the values copied from it.
q_run(
  table_at
  0
  "SELECT name FROM inventory.registrations"
  ${INV}
  --max-input-bytes
  1000)
q_refused(
  table_over
  "the limit of a source"
  "SELECT name FROM inventory.registrations"
  ${INV}
  --max-input-bytes
  8)
q_refused(
  time_none
  "0 ms, the limit"
  "${ORDERED}"
  ${SVC}
  --timeout-ms
  0)
refused(
  time_source
  "ms, the limit"
  "SELECT 1 FROM source('services.yaml')"
  --timeout-ms
  0)
execute_process(COMMAND "${MAKE_DB}" --members 2000 "${IN}/many.yaml")
refused(
  time_statement
  "200 ms, the limit"
  "SELECT count(*) FROM many a, many b, many c WHERE a.name <> b.name \
AND b.name <> c.name"
  --source
  "many=many.yaml#services"
  --timeout-ms
  200)
file(REMOVE "${IN}/many.yaml")
message("query.replay done")
