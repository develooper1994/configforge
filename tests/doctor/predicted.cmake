# Y-35: rule applicability and SARIF identity across line moves.
cmake_minimum_required(VERSION 3.10)

file(MAKE_DIRECTORY "${WORK}")
set(schema "${CMAKE_CURRENT_LIST_DIR}/../gen_check/app.schema.json")
file(READ "${CMAKE_CURRENT_LIST_DIR}/../gen_check/bad.toml" bad)
set(rules CFD007 CFD008 CFD018)
file(WRITE "${WORK}/severity.txt" "CFD007 error\nCFD008 error\nCFD018 error\n")

# Run the lint invocation in its own fixture directory and return stdout.
function(run_doctor name)
  execute_process(
    COMMAND "${DOCTOR}" lint "${name}" --fail-on never --severity severity.txt
            ${ARGN}
    WORKING_DIRECTORY "${WORK}"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "Doctor exit ${rc}: ${out}${err}")
  endif()
  set(out
      "${out}"
      PARENT_SCOPE)
endfunction()

# Write a source and generate a predicted report from the contract.
function(make_report name prefix)
  file(WRITE "${WORK}/bad.toml" "${prefix}${bad}")
  execute_process(
    COMMAND "${GEN}" check --schema "${schema}" --report "${name}" --unknown
            warn bad.toml
    WORKING_DIRECTORY "${WORK}"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "gen check exit ${rc}: ${out}${err}")
  endif()
endfunction()

# Require each of the observed-only rule notices exactly once.
function(check_notes out)
  foreach(id IN LISTS rules)
    string(
      REGEX
        MATCHALL
        "note: ${id} is off: the report is predicted from files, not observed"
        matches "${out}")
    list(LENGTH matches count)
    if(NOT count EQUAL 1 OR out MATCHES "${id} +error")
      message(
        FATAL_ERROR "expected one notice and no finding for ${id}: ${out}")
    endif()
  endforeach()
endfunction()

make_report(predicted.json "")
run_doctor(predicted.json)
check_notes("${out}")
if(NOT out MATCHES "CFD005[^\n]*server[.]prot[^\n]*server[.]port"
   OR NOT out MATCHES "CFD006[^\n]*server[.]port")
  message(FATAL_ERROR "static findings or nearest-name hint missing: ${out}")
endif()
run_doctor(predicted.json --format markdown)
check_notes("${out}")

# Each of the existing observed fixtures really triggers its rule. Mark the
# same report predicted to establish that a severity override cannot revive it.
file(
  WRITE "${WORK}/tracked.json"
  [=[
{
  "configforge_report": 1,
  "mode": "blind",
  "sources": [{"name": "test", "kind": "user-file", "rank": 1}],
  "keys": {
    "sample.setting": {
      "definition": {"type": "text"},
      "selected": {"source": "test"},
      "candidates": [{"source": "test", "present": true, "value": "example"}],
      "read": false
    }
  }
}
]=])
foreach(pair "CFD007|cf_fx_sources.json" "CFD008|cf_fx_prod.json"
             "CFD018|predicted/tracked.json")
  string(REPLACE "|" ";" fields "${pair}")
  list(GET fields 0 id)
  list(GET fields 1 name)
  file(READ "${WORK}/../${name}" observed)
  string(REGEX REPLACE "^[ \t\r\n]*[{]" "{\"predicted\":true," predicted
                       "${observed}")
  file(WRITE "${WORK}/observed.json" "${observed}")
  file(WRITE "${WORK}/as-predicted.json" "${predicted}")
  run_doctor(observed.json)
  if(NOT out MATCHES "${id} +error" OR out MATCHES " is off:")
    message(FATAL_ERROR "observed ${id} changed: ${out}")
  endif()
  run_doctor(as-predicted.json)
  check_notes("${out}")
endforeach()

# Check JSON notices and exact identity and coordinates for the refusal.
function(check_sarif text line column)
  check_notes("${text}")
  if(NOT text MATCHES "\"invocations\".*\"toolExecutionNotifications\""
     OR text MATCHES "\"ruleId\": \"CFD(007|008|018)\"")
    message(FATAL_ERROR "wrong predicted invocation or results: ${text}")
  endif()
  string(REGEX MATCHALL "\"ruleId\": \"[^\"]+\"" results "${text}")
  string(REGEX MATCHALL "\"configforge/v1\": \"[0-9a-f]+\"" hashes "${text}")
  list(LENGTH results nresults)
  list(LENGTH hashes nhashes)
  if(NOT nresults GREATER 0 OR NOT nresults EQUAL nhashes)
    message(FATAL_ERROR "each result needs its own fingerprint: ${text}")
  endif()
  foreach(hash IN LISTS hashes)
    string(REGEX REPLACE ".*\"([0-9a-f]+)\"$" "\\1" digits "${hash}")
    string(LENGTH "${digits}" n)
    if(NOT n EQUAL 16)
      message(FATAL_ERROR "not a sixteen-digit fingerprint: ${hash}")
    endif()
  endforeach()
  string(REGEX MATCH "\"ruleId\": \"CFD006\"[^\n]*server[.]port:[^\n]*" result
               "${text}")
  if(NOT result MATCHES "\"uri\": \"bad[.]toml\""
     OR NOT result MATCHES "\"startLine\": ${line}([^0-9]|$)")
    message(FATAL_ERROR "wrong location for refused key: ${result}")
  endif()
  if((column AND NOT result MATCHES "\"startColumn\": ${column}([^0-9]|$)")
     OR (NOT column AND result MATCHES "\"startColumn\""))
    message(FATAL_ERROR "wrong optional column: ${result}")
  endif()
  if(NOT CMAKE_VERSION VERSION_LESS "3.19")
    string(
      JSON n ERROR_VARIABLE err
      LENGTH "${text}"
             runs
             0
             invocations
             0
             toolExecutionNotifications)
    if(NOT err STREQUAL "NOTFOUND" OR NOT n EQUAL 3)
      message(FATAL_ERROR "not three JSON invocation notices: ${err}")
    endif()
    foreach(i IN ITEMS 0 1 2)
      string(
        JSON
        level
        GET
        "${text}"
        runs
        0
        invocations
        0
        toolExecutionNotifications
        ${i}
        level)
      if(NOT level STREQUAL "note")
        message(FATAL_ERROR "notification ${i} is not a note")
      endif()
    endforeach()
  endif()
  string(REGEX MATCH "\"configforge/v1\": \"[0-9a-f]+\"" fingerprint
               "${result}")
  set(fingerprint
      "${fingerprint}"
      PARENT_SCOPE)
endfunction()

# Keep an explicit column in one report, and exercise an older line-only
# place after regenerating from the same source file with its lines moved.
file(READ "${WORK}/predicted.json" report)
string(REGEX REPLACE "bad[.]toml:2(:[0-9]+)?" "bad.toml:2:19" report
                     "${report}")
file(WRITE "${WORK}/column.json" "${report}")
run_doctor(column.json --format sarif)
check_sarif("${out}" 2 19)
set(first "${fingerprint}")

make_report(shifted.json "# moved\n")
file(READ "${WORK}/shifted.json" report)
string(REGEX REPLACE "bad[.]toml:3:[0-9]+" "bad.toml:3" report "${report}")
file(WRITE "${WORK}/shifted.json" "${report}")
run_doctor(shifted.json --format sarif)
check_sarif("${out}" 3 0)
if(NOT fingerprint STREQUAL first)
  message(FATAL_ERROR "moving a line changed the finding identity")
endif()

# Y-37: only file-origin presence is reported, even for a shadowed value.
file(WRITE "${WORK}/secrets.toml"
     "db.password = \"synthetic-value-a\"\ndb.pasword = \"synthetic-value-b\"\nserver.port = 80\n")
file(WRITE "${WORK}/override.toml" "db.password = \"synthetic-value-c\"\n")
execute_process(
  COMMAND "${GEN}" check --schema "${schema}" --report secrets.json
          --unknown warn secrets.toml override.toml
  WORKING_DIRECTORY "${WORK}" RESULT_VARIABLE rc OUTPUT_VARIABLE out
  ERROR_VARIABLE err)
if(NOT rc EQUAL 0 OR "${out}${err}" MATCHES "synthetic-value-")
  message(FATAL_ERROR "predicted report generation failed or disclosed a value")
endif()
execute_process(
  COMMAND "${DOCTOR}" lint secrets.json
  WORKING_DIRECTORY "${WORK}" RESULT_VARIABLE rc OUTPUT_VARIABLE out
  ERROR_VARIABLE err)
if(NOT rc EQUAL 1 OR "${out}${err}" MATCHES "synthetic-value-")
  message(FATAL_ERROR "expected a nonzero finding exit without disclosed values")
endif()
foreach(case "db.password;secrets;1" "db.pasword;secrets;2"
             "db.password;override;1")
  list(GET case 0 key)
  list(GET case 1 file)
  list(GET case 2 line)
  if(NOT out MATCHES "CFD022 +error[^\n]*${key}[^\n]*${file}[.]toml:${line}")
    message(FATAL_ERROR "missing CFD022 for ${key} at ${file}:${line}")
  endif()
endforeach()
if(out MATCHES "CFD022[^\n]*server[.]port")
  message(FATAL_ERROR "CFD022 warned about a public setting")
endif()
file(WRITE "${WORK}/warning.txt" "CFD022 warning\n")
execute_process(
  COMMAND "${DOCTOR}" lint secrets.json --severity warning.txt --fail-on never
  WORKING_DIRECTORY "${WORK}" RESULT_VARIABLE rc OUTPUT_VARIABLE out
  ERROR_VARIABLE err)
if(NOT rc EQUAL 0 OR err MATCHES "synthetic-value-")
  message(FATAL_ERROR "expected a successful override without disclosed values")
endif()
if(NOT out MATCHES "CFD022 +warning" OR out MATCHES "CFD022 +error|synthetic-value-")
  message(FATAL_ERROR "CFD022 ignored severity override or disclosed a value")
endif()
file(READ "${WORK}/secrets.json" report)
if(report MATCHES "synthetic-value-")
  message(FATAL_ERROR "the blind report disclosed a value")
endif()
string(REGEX REPLACE "\"predicted\"[ \t]*:[ \t]*true" "\"predicted\":false"
                     observed "${report}")
file(WRITE "${WORK}/observed-secrets.json" "${observed}")
run_doctor(observed-secrets.json)
if(out MATCHES "CFD022|synthetic-value-")
  message(FATAL_ERROR "CFD022 ran on an observed report or disclosed a value")
endif()
string(REGEX REPLACE "\"kind\"[ \t]*:[ \t]*\"file\"" "\"kind\":\"env\""
                     env "${report}")
if(env STREQUAL report)
  message(FATAL_ERROR "did not exercise the source-kind exclusion")
endif()
file(WRITE "${WORK}/env-secrets.json" "${env}")
run_doctor(env-secrets.json)
if(out MATCHES "CFD022|synthetic-value-")
  message(FATAL_ERROR "CFD022 treated an environment source as a checked file")
endif()
