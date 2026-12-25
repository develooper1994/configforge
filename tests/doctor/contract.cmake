# CFD012 by a contract (D-284): lint --schema and diff --schema.
cmake_minimum_required(VERSION 3.10)

set(dir "${CMAKE_CURRENT_BINARY_DIR}/contract")
file(REMOVE_RECURSE "${dir}")
file(MAKE_DIRECTORY "${dir}")

# Guarantee: run Doctor on the reports written here and capture its output.
function(doctor_run expected)
  execute_process(
    COMMAND ${DOCTOR} ${ARGN}
    WORKING_DIRECTORY "${dir}"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
  if(NOT rc STREQUAL expected)
    message("${out}${err}")
    message(FATAL_ERROR "${ARGN}: expected exit ${expected}, got ${rc}")
  endif()
  string(REGEX REPLACE " +" " " out "${out}${err}")
  # A list of findings cannot hold the semicolon that is in some.
  string(REPLACE ";" "," out "${out}")
  set(all
      "${out}"
      PARENT_SCOPE)
endfunction()

# Guarantee: the last output has these CFD012 findings and no other.
function(findings what)
  string(REGEX MATCHALL "CFD012 [^\n]*" found "${all}")
  list(LENGTH found count)
  list(LENGTH ARGN wanted)
  foreach(one ${ARGN})
    string(FIND "${all}" "CFD012 ${one}\n" at)
    if(at EQUAL -1)
      message("${all}")
      message(FATAL_ERROR "${what}: no finding '${one}'")
    endif()
  endforeach()
  if(NOT count EQUAL wanted)
    message("${all}")
    message(FATAL_ERROR "${what}: ${count} findings, expected ${wanted}")
  endif()
endfunction()

# One key of a report. `definition` is "null" for a key that the program does
# not define.
function(key result name definition)
  if(NOT definition STREQUAL "null")
    set(definition "{\"type\":\"${definition}\"}")
  endif()
  string(CONCAT text "\"${name}\":{\"definition\":${definition},"
                "\"candidates\":[{\"source\":\"env\",\"value\":\"1\"}],"
                "\"selected\":{\"source\":\"env\"}}")
  set(${result}
      "${text}"
      PARENT_SCOPE)
endfunction()

function(report file)
  string(REPLACE ";" "," keys "${ARGN}")
  file(WRITE "${dir}/${file}"
       "{\"configforge_report\":1,\"mode\":\"full\",\"keys\":{${keys}}}")
endfunction()

file(
  WRITE "${dir}/contract.json"
  [[{"type": "object",
  "properties": {
    "name": {"type": "string"},
    "limit": {"type": "integer", "default": 3},
    "old": {"type": "integer", "default": 1, "deprecated": true},
    "tags": {"type": "array", "items": {"type": "string"}, "default": ["a"]},
    "server": {"type": "object", "required": ["host"], "properties": {
      "host": {"type": "string"}}},
    "peers": {"type": "array", "items": {"type": "object", "properties": {
      "port": {"type": "integer", "default": 1}}}},
    "extra": {"type": "object", "additionalProperties": true}}}
]])

key(host server.host text)
key(limit limit int)
key(count tags.count int)
key(peer peers.0.port int)
key(open extra.any null)
key(typo server.hots null)
key(unread name null)
key(more verbose bool)

# What the contract always has is there; what a report may leave out (`name`,
# `old`, the members of `peers`) is no finding, nor is a key below `extra`.
report(fits.json "${host}" "${limit}" "${count}" "${peer}" "${open}")
doctor_run(0 lint fits.json --schema contract.json)
findings("a report that fits")
report(lacks.json "${count}" "${typo}")
doctor_run(0 lint lacks.json --schema contract.json)
findings(
  "a report that lacks keys"
  "warning server.host in the contract, absent in lacks.json"
  "warning limit in the contract, absent in lacks.json"
  "warning server.hots in lacks.json, not in the contract")

# A key that the contract has and the program that wrote the report does not
# define: it was set, and nothing reads it.
report(older.json "${host}" "${limit}" "${count}" "${unread}")
doctor_run(0 lint older.json --schema contract.json)
string(CONCAT older "warning name in the contract, but the program that wrote "
              "older.json does not define it")
findings("a program older than the contract" "${older}")

# Without --schema there is no contract to be outside of.
doctor_run(0 lint lacks.json)
findings("a lint without a contract")

# It is a finding as any other. (CFD005 has the misspelt key by the report's own
# definitions, with a contract or without.)
doctor_run(1 lint lacks.json --schema contract.json --fail-on warning)
file(WRITE "${dir}/accepted.txt"
     "CFD012 server.host\nCFD012 limit\nCFD012 server.hots\nCFD005 server.hots\n")
doctor_run(0 lint lacks.json --schema contract.json --baseline accepted.txt
           --fail-on warning)
findings("a baseline")
file(WRITE "${dir}/levels.txt" "CFD012 error\n")
doctor_run(1 lint lacks.json --schema contract.json --severity levels.txt)
doctor_run(0 lint lacks.json --schema contract.json --format sarif)
if(NOT all MATCHES "\"ruleId\": *\"CFD012\"")
  message("${all}")
  message(FATAL_ERROR "SARIF without the findings of the contract")
endif()

# Only what the change did: it dropped `limit`; the misspelt key was there.
report(before.json "${count}" "${limit}" "${typo}")
doctor_run(0 lint lacks.json --schema contract.json --base before.json
           --only-changed)
findings("only what changed" "warning limit in the contract, absent in lacks.json")

# Of two reports: a key that one lacks is said once, with what the contract
# says of it, and what both have or lack once too.
report(left.json "${host}" "${count}" "${typo}" "${more}")
report(right.json "${count}" "${typo}" "${unread}")
doctor_run(0 diff left.json right.json --schema contract.json --fail-on never)
string(CONCAT gone "warning server.host present in left.json, absent in right.json, "
              "the contract has it")
string(CONCAT more "warning verbose present in left.json, absent in right.json, "
              "the contract does not have it")
string(CONCAT name "warning name present in right.json, absent in left.json, "
              "the contract has it")
findings(
  "two reports"
  "${gone}"
  "${more}"
  "${name}"
  "warning limit in the contract, absent in left.json and right.json"
  "warning server.hots in left.json and right.json, not in the contract")

# A file that is no contract, one that is not there, and the commands that
# take none.
doctor_run(2 lint fits.json --schema fits.json)
doctor_run(2 lint fits.json --schema none.json)
doctor_run(2 lint fits.json --schema)
doctor_run(2 drift left.json right.json --schema contract.json)
file(REMOVE_RECURSE "${dir}")
