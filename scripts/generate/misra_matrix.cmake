# docs/compliance/Matrix.md: the status of every MISRA C rule, written from the
# record.
#
#   cmake -DWRITE=docs/compliance/Matrix.md -P scripts/generate/misra_matrix.cmake
#                                  replaces the whole page
#   cmake -DOUT=<file> -P scripts/generate/misra_matrix.cmake
#                                  writes the page elsewhere
#   -DRULES=<list> -DRECORD=<file> the two inputs, docs/compliance/rules.txt
#                                  and docs/compliance/deviations.txt by default
#
# It reads those two files and nothing else, so its output is the same on
# every machine. rules.txt is the inventory (<id> | <kind> | <addon>, ids
# only, D-152) and deviations.txt is the record gate.misra holds. A status is
# one of, the first that holds:
#
#   ignored      the record's `ignore` line: judged where the program is whole
#   backlog      some `backlog` line for the rule (reports and files counted)
#   deviation    some `deviation` line (the record's reason, its first sentence)
#   tool         some `tool` line: the code complies and the addon is wrong
#   clean        the addon dispatches a check for it and the record has no line
#                for it: not a claim of conformance
#   not checked  the addon dispatches no check for it: a review reads it
#
# The script fails on a record line for a rule rules.txt lacks, on a duplicate
# or malformed id, and on a record line of an unknown kind. A rule of the
# record that rules.txt marks as not dispatched by the addon fails too: one of
# the two is wrong.
#
# Written in CMake for the reason the other scripts are: it runs wherever
# the build does.

cmake_minimum_required(VERSION 3.10)

get_filename_component(REPO "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
if(NOT DEFINED WRITE AND NOT DEFINED OUT)
  message(
    FATAL_ERROR
      "misra_matrix.cmake: give -DWRITE=<page> or -DOUT=<file> (see the top "
      "of the script)")
endif()
if(NOT DEFINED RULES)
  set(RULES "${REPO}/docs/compliance/rules.txt")
endif()
if(NOT DEFINED RECORD)
  set(RECORD "${REPO}/docs/compliance/deviations.txt")
endif()
foreach(input IN ITEMS "${RULES}" "${RECORD}")
  if(NOT EXISTS "${input}")
    message(FATAL_ERROR "misra_matrix.cmake: no file at ${input}")
  endif()
endforeach()

set(CF_MATRIX_STATUSES ignored backlog deviation tool clean "not checked")

# The lines of a file with ; and [ ] protected while they are a CMake list.
function(cf_matrix_lines file out)
  file(READ "${file}" text)
  string(REPLACE "\r" "" text "${text}")
  string(REPLACE ";" "@SEMI@" text "${text}")
  string(REPLACE "[" "@LB@" text "${text}")
  string(REPLACE "]" "@RB@" text "${text}")
  string(REPLACE "\n" ";" text "${text}")
  # cmake-lint: disable=C0103
  set("${out}"
      "${text}"
      PARENT_SCOPE)
endfunction()

# A reason cut at its first sentence, a pipe turned into a slash.
function(cf_matrix_sentence reason out)
  if(reason MATCHES "^([^.]*)[.]( |$)")
    set(first "${CMAKE_MATCH_1}")
  else()
    set(first "${reason}")
  endif()
  string(REPLACE "|" "/" first "${first}")
  # cmake-lint: disable=C0103
  set("${out}"
      "${first}"
      PARENT_SCOPE)
endfunction()

# ---- the inventory -----------------------------------------------------
cf_matrix_lines("${RULES}" lines)
set(ids "")
set(lineno 0)
foreach(line IN LISTS lines)
  math(EXPR lineno "${lineno} + 1")
  string(STRIP "${line}" line)
  if(line STREQUAL "" OR line MATCHES "^#")
    continue()
  endif()
  set(where "${RULES}:${lineno}")
  if(NOT line MATCHES "^([^|]*)[|]([^|]*)[|]([^|]*)$")
    message(FATAL_ERROR "${where}: want '<id> | <kind> | <addon>'")
  endif()
  string(STRIP "${CMAKE_MATCH_1}" id)
  string(STRIP "${CMAKE_MATCH_2}" kind)
  string(STRIP "${CMAKE_MATCH_3}" addon)
  if(kind STREQUAL "rule")
    set(prefix "R")
  elseif(kind STREQUAL "directive")
    set(prefix "D")
  else()
    message(FATAL_ERROR "${where}: kind '${kind}' is not rule or directive")
  endif()
  if(NOT id MATCHES "^${prefix}[.]([0-9]+)[.]([0-9]+)$")
    message(FATAL_ERROR "${where}: '${id}' is not ${prefix}.n.m for a ${kind}")
  endif()
  set(group "${CMAKE_MATCH_1}")
  if(NOT addon STREQUAL "yes" AND NOT addon STREQUAL "no")
    message(FATAL_ERROR "${where}: addon is yes or no, not '${addon}'")
  endif()
  if(id IN_LIST ids)
    message(FATAL_ERROR "${where}: ${id} appears twice")
  endif()
  list(APPEND ids "${id}")
  set(addon_${id} "${addon}")
  set(group_${id} "${group}")
  if(prefix STREQUAL "D")
    list(APPEND directive_ids "${id}")
  else()
    if(NOT group IN_LIST rule_groups)
      list(APPEND rule_groups "${group}")
    endif()
    list(APPEND group_ids_${group} "${id}")
  endif()
endforeach()
list(LENGTH ids total)
if(total EQUAL 0)
  message(FATAL_ERROR "${RULES}: no rules")
endif()

# ---- the record --------------------------------------------------------
cf_matrix_lines("${RECORD}" lines)
set(version "")
set(lineno 0)
foreach(line IN LISTS lines)
  math(EXPR lineno "${lineno} + 1")
  string(STRIP "${line}" line)
  if(line STREQUAL "" OR line MATCHES "^#")
    continue()
  endif()
  set(where "${RECORD}:${lineno}")
  if(line MATCHES "^tool [|] cppcheck [|] ([0-9][0-9.]*)$")
    set(version "${CMAKE_MATCH_1}")
    continue()
  endif()
  if(line MATCHES "^ignore [|] ([^ ]+) [|] (.*)$")
    set(key "${CMAKE_MATCH_1}")
    set(kind "ignore")
    set(count 0)
    set(file "")
    set(reason "${CMAKE_MATCH_2}")
  elseif(line MATCHES "^([^ ]+) [|] ([^ ]+) [|] ([0-9]+) [|] ([a-z]+) [|] (.*)$")
    set(key "${CMAKE_MATCH_1}")
    set(file "${CMAKE_MATCH_2}")
    set(count "${CMAKE_MATCH_3}")
    set(kind "${CMAKE_MATCH_4}")
    set(reason "${CMAKE_MATCH_5}")
  else()
    message(FATAL_ERROR "${where}: not a line of the record")
  endif()
  if(NOT kind MATCHES "^(ignore|backlog|deviation|tool)$")
    message(FATAL_ERROR "${where}: unknown kind '${kind}'")
  endif()
  if(key MATCHES "^D[.]")
    set(id "${key}")
  else()
    set(id "R.${key}")
  endif()
  if(NOT id IN_LIST ids)
    message(FATAL_ERROR "${where}: ${id} is not in ${RULES} (one is wrong)")
  endif()
  if(NOT kind STREQUAL "ignore" AND addon_${id} STREQUAL "no")
    message(
      FATAL_ERROR
        "${where}: ${id} has reports, yet ${RULES} says the addon "
        "dispatches no check for it (one is wrong)")
  endif()
  cf_matrix_sentence("${reason}" sentence)
  if(NOT kind IN_LIST kinds_${id})
    list(APPEND kinds_${id} "${kind}")
    set(note_${kind}_${id} "${sentence}")
  endif()
  if(NOT kind STREQUAL "ignore")
    if(NOT DEFINED reports_${id})
      set(reports_${id} 0)
    endif()
    math(EXPR reports_${id} "${reports_${id}} + ${count}")
    list(APPEND files_${id} "${file}")
  endif()
endforeach()
if(version STREQUAL "")
  message(FATAL_ERROR "${RECORD}: no `tool | cppcheck | <version>` line")
endif()

# ---- the status of each id, and the counts ------------------------------
foreach(status IN LISTS CF_MATRIX_STATUSES)
  set(count_${status} 0)
endforeach()
foreach(id IN LISTS ids)
  set(status "")
  set(note "")
  foreach(kind IN ITEMS ignore backlog deviation tool)
    if(status STREQUAL "" AND kind IN_LIST kinds_${id})
      if(kind STREQUAL "ignore")
        set(status "ignored")
      else()
        set(status "${kind}")
      endif()
      set(note "${note_${kind}_${id}}")
    endif()
  endforeach()
  if(status STREQUAL "")
    if(addon_${id} STREQUAL "yes")
      set(status "clean")
      set(note "-")
    else()
      set(status "not checked")
      set(note "review")
    endif()
  endif()
  if(note STREQUAL "")
    set(note "-")
  endif()
  list(REMOVE_DUPLICATES files_${id})
  list(LENGTH files_${id} nfiles)
  if(nfiles EQUAL 0)
    set(reports "-")
    set(nfiles "-")
  else()
    set(reports "${reports_${id}}")
  endif()
  math(EXPR count_${status} "${count_${status}} + 1")
  set(row_${id} "| ${id} | ${status} | ${reports} | ${nfiles} | ${note} |\n")
endforeach()

# ---- the page ----------------------------------------------------------
list(LENGTH directive_ids ndirectives)
math(EXPR nrules "${total} - ${ndirectives}")
string(
  CONCAT
    result
    "<!-- generated by `scripts/generate/misra_matrix.cmake`; edit "
    "`docs/compliance/deviations.txt` and `docs/compliance/rules.txt`, not "
    "this page -->\n"
    "# MISRA C:2012: the status of every rule\n\n"
    "Every directive (D) and rule (R) of MISRA C:2012 with Amendments 1 to 4, "
    "by number only (D-152; MISRA's texts and categories are under copyright "
    "and stay out). The statuses are read from the record "
    "(`docs/compliance/deviations.txt`, measured with cppcheck ${version}) and "
    "from which rules the addon dispatches a check for "
    "(`docs/compliance/rules.txt`).\n\n"
    "A `clean` rule has no recorded finding for the measured profile; that is "
    "not a claim of conformance. A `not checked` rule is one the addon does "
    "not check: it is read by a person (`review`); silence about it is not "
    "compliance. A public header holds no `backlog` (D-151). A rule with "
    "lines of several kinds shows the stricter first: `backlog`, then "
    "`deviation`, then `tool`.\n\n"
    "Directives and rules: ${total} (${ndirectives} directives, ${nrules} "
    "rules).\n\n"
    "| Status | Count |\n| ------ | ----- |\n")
foreach(status IN LISTS CF_MATRIX_STATUSES)
  string(APPEND result "| `${status}` | ${count_${status}} |\n")
endforeach()
set(header "| Rule | Status | Reports | Files | Note |\n"
           "| ---- | ------ | ------- | ----- | ---- |\n")
string(CONCAT header ${header})
if(directive_ids)
  string(APPEND result "\n## Directives\n\n${header}")
  foreach(id IN LISTS directive_ids)
    string(APPEND result "${row_${id}}")
  endforeach()
endif()
foreach(group IN LISTS rule_groups)
  string(APPEND result "\n## Rule ${group}\n\n${header}")
  foreach(id IN LISTS group_ids_${group})
    string(APPEND result "${row_${id}}")
  endforeach()
endforeach()
string(REPLACE "@SEMI@" ";" result "${result}")
string(REPLACE "@LB@" "[" result "${result}")
string(REPLACE "@RB@" "]" result "${result}")

set(target "${OUT}")
if(DEFINED WRITE)
  set(target "${WRITE}")
endif()
include("${REPO}/cmake/ConfigForgeVersion.cmake")
configforge_write_lf("${target}" "${result}")
