# Y-45 (D-246): a PostgreSQL table through a connection profile. The pilot's
# statement unedited, a pushed condition and its value as a parameter, text
# that must not be pushed, every type, and the refusals - each result the
# same with the pushdown on and off.
#
# Run with -DQUERY=<configforge-query> -DWORK=<a directory of its own> and
# -DYAML as built. The environment names the server: CF_TEST_PG is a profile
# of CONFIGFORGE_CONFIG_DIR, and its database holds data/remote.sql. Without
# CF_TEST_PG the test is skipped.
if("$ENV{CF_TEST_PG}" STREQUAL "")
  message("skipped: CF_TEST_PG names no connection profile")
  return()
endif()
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}/profiles")
set(DATA "${CMAKE_CURRENT_LIST_DIR}/data")
set(PROFILE "$ENV{CF_TEST_PG}")
file(READ "$ENV{CONFIGFORGE_CONFIG_DIR}/profiles/${PROFILE}.conf" CONF)
if(NOT CONF MATCHES "(^|\n)password_env *= *([A-Za-z0-9_]+)")
  message(FATAL_ERROR "the profile '${PROFILE}' has no password_env")
endif()
set(PASSWORD "$ENV{${CMAKE_MATCH_2}}")
if(PASSWORD STREQUAL "")
  message(FATAL_ERROR "the profile's password is not in the environment")
endif()
file(WRITE "${WORK}/profiles/good.conf" "${CONF}")
string(REGEX REPLACE "(^|\n)port *= *[0-9]+" "\\1port = 1" other "${CONF}")
file(WRITE "${WORK}/profiles/port.conf" "${other}")
string(REGEX REPLACE "password_env *= *[A-Za-z0-9_]+"
                     "password_env = CF_TEST_PG_WRONG" other "${CONF}")
file(WRITE "${WORK}/profiles/password.conf" "${other}")
string(REPLACE "CF_TEST_PG_WRONG" "CF_TEST_PG_UNSET" other "${other}")
file(WRITE "${WORK}/profiles/unset.conf" "${other}")
file(WRITE "${WORK}/profiles/part.conf" "host = 127.0.0.1\n")
file(WRITE "${WORK}/profiles/two.conf" "host = a,b\ndatabase = x\nuser = x\n")
set(ENV{CONFIGFORGE_CONFIG_DIR} "${WORK}")
set(ENV{CF_TEST_PG_WRONG} "not-the-word-9471")
unset(ENV{CF_TEST_PG_UNSET})

# q_run(<name> <expected-exit> <arg>...): sets q_out and q_err. No run says
# the password.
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
  foreach(secret "${PASSWORD}" "not-the-word-9471")
    string(FIND "${out}${err}" "${secret}" at)
    if(NOT at EQUAL -1)
      message(FATAL_ERROR "${name}: a message holds the password")
    endif()
  endforeach()
  set(q_out "${out}" PARENT_SCOPE)
  set(q_err "${err}" PARENT_SCOPE)
endfunction()

function(q_refused name pattern)
  q_run(${name} 2 ${ARGN})
  if(NOT "${q_out}" STREQUAL "")
    message(FATAL_ERROR "${name}: printed a result on a refusal:\n${q_out}")
  endif()
  if(NOT "${q_err}" MATCHES "${pattern}")
    message(FATAL_ERROR "${name}: no match for ${pattern} in\n${q_err}")
  endif()
endfunction()

# q_same(<name> <rows> <scan-pattern> <arg>...): the rows as JSON, one
# answer with the pushdown on and off, and the scan --explain shows.
function(q_same name rows scan)
  q_run(${name} 0 ${ARGN} --format json --explain)
  if(NOT "${q_out}" STREQUAL "${rows}")
    message(FATAL_ERROR "${name}: the rows are not\n${rows}but\n${q_out}")
  endif()
  if(NOT "${q_err}" MATCHES "${scan}")
    message(FATAL_ERROR "${name}: no match for ${scan} in\n${q_err}")
  endif()
  set(said "${q_err}")
  q_run(${name}_off 0 ${ARGN} --format json --explain --pushdown off)
  if(NOT "${q_out}" STREQUAL "${rows}")
    message(FATAL_ERROR "${name}: --pushdown off gives other rows:\n${q_out}")
  endif()
  if("${q_err}" MATCHES "WHERE")
    message(FATAL_ERROR "${name}: --pushdown off sent a condition:\n${q_err}")
  endif()
  set(q_err "${said}" PARENT_SCOPE)
endfunction()

set(PG "postgres:good/inventory")

# 1. The pilot's statement, its inventory a server's.
if(YAML)
  string(
    CONCAT SQL "SELECT s.name, s.port AS configured_port, "
           "r.port AS registered_port FROM docs.services AS s "
           "LEFT JOIN inventory.registrations AS r ON r.name = s.name "
           "WHERE r.name IS NULL OR r.port IS NULL OR r.port <> s.port "
           "ORDER BY s.name;")
  string(
    CONCAT PILOT "[\n"
           "  {\"name\": \"changed\", \"configured_port\": 443, "
           "\"registered_port\": 444},\n"
           "  {\"name\": \"missing\", \"configured_port\": 443, "
           "\"registered_port\": null},\n"
           "  {\"name\": \"unreported\", \"configured_port\": 443, "
           "\"registered_port\": null}\n]\n")
  set(DOC "docs.services=${DATA}/services.yaml#services")
  q_same(pilot "${PILOT}" "FROM inventory.registrations\n" "${SQL}" --source
         "${DOC},inventory.registrations=${PG}.registrations")
  # A condition below the side that makes NULLs would add a row here.
  string(
    CONCAT SQL "SELECT s.name FROM docs.services AS s "
           "LEFT JOIN inventory.registrations AS r ON r.name = s.name "
           "WHERE r.port IS NULL AND r.name IS NULL ORDER BY s.name")
  q_same(null_side "[\n  {\"name\": \"missing\"}\n]\n"
         "evaluated here: r.port IS NULL .the table is the right side" "${SQL}"
         --source "${DOC},${PG}.registrations")
endif()

# 2. A pushed condition, its value a parameter.
q_same(
  pushed
  "[\n  {\"name\": \"changed\", \"port\": 444}\n]\n"
  "SELECT name, port FROM inventory.registrations WHERE port = .1 \\[.1 = 444\\]"
  "SELECT r.name, r.port FROM inventory.registrations AS r WHERE r.port = 444 ORDER BY r.name;"
  --source "${PG}.registrations")
q_same(
  turned "[\n  {\"name\": \"same\"}\n]\n"
  "SELECT name, port FROM inventory.registrations WHERE port < .1 AND port IS NOT NULL \\[.1 = 444\\]"
  "SELECT name FROM registrations WHERE 444 > port AND port IS NOT NULL"
  --source "${PG}.registrations")

# 3. Text goes only where the server orders it by its bytes.
q_same(
  collation "[\n  {\"label\": \"a b\"}\n]\n"
  "collation is not C.*SELECT label FROM inventory.labels\n"
  "SELECT t.label FROM labels AS t WHERE t.label > 'a'" --source "${PG}.labels")
if("${q_err}" MATCHES "WHERE")
  message(FATAL_ERROR "collation: the comparison was sent:\n${q_err}")
endif()
q_same(bytes "[\n  {\"plain\": \"a b\"}\n]\n" "WHERE plain > .1 \\[.1 = a\\]"
       "SELECT plain FROM labels WHERE plain > 'a'" --source "${PG}.labels")
q_same(quoted "[]\n" "\\[.1 = x' OR ''='\\]"
       "SELECT plain FROM labels WHERE plain = 'x'' OR ''''='''" --source
       "${PG}.labels")

# 4. Every type, and the ends of each.
string(
  CONCAT KINDS "[\n"
         "  {\"id\": -9223372036854775808, \"small\": -32768, \"yes\": 1, "
         "\"ratio\": 0.5, \"single\": 0.25, \"padded\": \"ab  \", "
         "\"short\": \"x\", \"raw\": {\"$blob\": \"0041\"}, "
         "\"Odd \\\"name\": \"q\"}\n]\n")
q_same(kinds "${KINDS}" "WHERE yes = .1 \\[.1 = 1\\]"
       "SELECT * FROM kinds WHERE yes = 1" --source "${PG}.kinds")
q_same(ends "[\n  {\"id\": 9223372036854775807, \"short\": \"\"}\n]\n"
       "WHERE small > .1 AND yes = .2 \\[.1 = -5, .2 = 0\\]"
       "SELECT id, short FROM kinds WHERE small > -5 AND yes = 0" --source
       "${PG}.kinds")
q_same(count "[\n  {\"n\": 3}\n]\n" "FROM inventory.kinds"
       "SELECT COUNT(*) AS n FROM kinds" --source "${PG}.kinds")
# Compared here: a type's value with another's literal, and a real.
q_same(mixed "[\n  {\"n\": 0}\n]\n" "the literal is no whole number"
       "SELECT COUNT(*) AS n FROM kinds WHERE id = 1.5" --source "${PG}.kinds")
q_same(real "[\n  {\"id\": -9223372036854775808}\n]\n" "in its own way"
       "SELECT id FROM kinds WHERE ratio > 0" --source "${PG}.kinds")

# A column of a type that is not read is refused only where it is read.
q_run(unread 0 "SELECT id FROM amounts" --source "${PG}.amounts")
q_run(unread_off 0 "SELECT id FROM amounts" --source "${PG}.amounts" --pushdown
      off)
q_run(unread_first 0 "SELECT id AS item FROM spent ORDER BY item" --source
      "${PG}.spent")
# The limit is on what the server sends, which without the pushdown is every
# column: 16 bytes of `id` here, and 23 more beside them.
q_run(sent 0 "SELECT id FROM kinds" --source "${PG}.kinds" --max-input-bytes 20)
q_refused(sent_unread "more than 20 bytes, the limit of a source"
          "SELECT id FROM kinds" --source "${PG}.kinds" --max-input-bytes 20
          --pushdown off)
q_refused(numeric "'amount' is of the type numeric" "SELECT amount FROM amounts"
          --source "${PG}.amounts")
q_refused(nan "'ratio' has a value the tool cannot hold"
          "SELECT ratio FROM amounts" --source "${PG}.amounts")

# 5. The refusals; q_run looks for the password in each.
set(ONE "SELECT name FROM registrations")
q_refused(wrong_port "postgres:port/.*cannot connect" "${ONE}" --source
          "postgres:port/inventory.registrations")
q_refused(wrong_password "postgres:password/.*cannot connect" "${ONE}" --source
          "postgres:password/inventory.registrations")
q_refused(unset_password "names 'CF_TEST_PG_UNSET', which is not set" "${ONE}"
          --source "postgres:unset/inventory.registrations")
q_refused(part "postgres:part.*database" "${ONE}" --source
          "postgres:part/inventory.registrations")
q_refused(two_hosts "host is one name or address" "${ONE}" --source
          "postgres:two/inventory.registrations")
q_refused(no_profile "postgres:none" "${ONE}" --source
          "postgres:none/inventory.registrations")
q_refused(no_table "no such table" "SELECT a FROM nowhere" --source
          "${PG}.nowhere")
q_refused(shape "is not postgres:<profile>/<schema>.<table>" "${ONE}" --source
          "postgres:../good/inventory.registrations")

# 6. A held scan ends at the deadline, not at the server's leisure.
q_refused(held "ran past 700 ms, the limit" "SELECT n FROM held" --source
          "${PG}.held" --timeout-ms 700)

# 7. The manifest names the profile and nothing else of the connection.
q_run(emitted 0 "${ONE}" --source "${PG}.registrations" --emit-sql standard)
if(NOT "${q_out}" MATCHES "\"adapter\": \"postgres\", \"profile\": \"good\"")
  message(FATAL_ERROR "emitted: no profile in the manifest:\n${q_out}")
endif()

# 8. A schema whole, as one document (Q-4, D-317).
q_run(whole 0 --document --source "postgres:good/company" --format json --nest
      emp.dept)
string(REGEX REPLACE "[ \n]" "" q_out "${q_out}")
set(WHOLE
    "{\"dept\":[{\"id\":1,\"name\":\"a\",\"open\":false,\"emp\":[{\"id\":2,\"Dept\":-0.0}]},{\"id\":2,\"name\":\"b\",\"open\":true,\"emp\":[{\"id\":1,\"Dept\":-2.0},{\"id\":3,\"Dept\":1.5}]}],\"Emp\":[]}"
)
if(NOT "${q_out}" STREQUAL "${WHOLE}")
  message(FATAL_ERROR "whole: the document is\n${q_out}\nnot\n${WHOLE}")
endif()
if(NOT "${q_err}" MATCHES "not in the document: 1 views, 0 triggers")
  message(FATAL_ERROR "whole: the view is not said: ${q_err}")
endif()
q_run(cased 0 --document --source "postgres:good/cased" --format json --nest c.up)
string(REGEX REPLACE "[ \n]" "" q_out "${q_out}")
if(NOT "${q_out}" MATCHES "\"p\":\\[{\"K\":2,\"k\":1,\"c\":\\[{\"id\":5}\\]}\\]")
  message(FATAL_ERROR "cased: the wrong one of two names: ${q_out}")
endif()
q_run(heirs 0 --document --source "postgres:good/heirs" --format json)
string(REGEX REPLACE "[ \n]" "" q_out "${q_out}")
if(NOT "${q_out}" STREQUAL
   "{\"up\":[{\"id\":1}],\"down\":[{\"id\":2,\"extra\":\"x\"}],\"parts\":[{\"id\":7}]}")
  message(FATAL_ERROR "heirs: a row is in two tables, or in none: ${q_out}")
endif()
q_refused(whole_type "amount.*numeric" --document --source
          "postgres:good/inventory" --format json)
q_refused(whole_none "there is no table in it" --document --source
          "postgres:good/nowhere" --format json)
foreach(shape records nodes)
  string(REPLACE "records" "made" schema "${shape}")
  execute_process(
    COMMAND "${CODEC}" convert "${DATA}/../../codec/data/sql-${shape}.json" --to
            json
    OUTPUT_VARIABLE WHOLE
    RESULT_VARIABLE rc)
  foreach(from ${schema} copied_${schema})
    q_run(${from} 0 --document --source "postgres:good/${from}" --format json)
    if(NOT rc EQUAL 0 OR NOT "${q_out}" STREQUAL "${WHOLE}")
      message(FATAL_ERROR "${from}: the document is\n${q_out}\nnot\n${WHOLE}")
    endif()
  endforeach()
endforeach()
