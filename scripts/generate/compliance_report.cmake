# The compliance report of a release: one Markdown file made from the record
# (docs/compliance/deviations.txt) and the matrix (docs/compliance/Matrix.md's
# generator), of the tagged commit (D-153).
#
#   cmake -DVERSION=<x.y.z> -DTAG=<tag> -DCOMMIT=<sha> -DOUT=<file>
#         -P scripts/generate/compliance_report.cmake
#   -DRULES=<list> -DRECORD=<file> the two inputs, as for misra_matrix.cmake
#
# It runs misra_matrix.cmake through include(), so the counts it prints are
# the matrix's and it cannot say what the matrix does not. It fails when an
# input is wrong, which fails the release workflow.

cmake_minimum_required(VERSION 3.10)

foreach(var IN ITEMS VERSION TAG COMMIT OUT)
  if(NOT DEFINED ${var} OR "${${var}}" STREQUAL "")
    message(FATAL_ERROR "compliance_report.cmake: give -D${var}=... (see the "
                        "top of the script)")
  endif()
endforeach()

get_filename_component(CF_REPORT_REPO "${CMAKE_CURRENT_LIST_DIR}/../.."
                       ABSOLUTE)
set(CF_REPORT_OUT "${OUT}")
if(NOT DEFINED RECORD)
  set(RECORD "${CF_REPORT_REPO}/docs/compliance/deviations.txt")
endif()
set(CF_REPORT_RECORD "${RECORD}")

# The matrix, through its own generator, into a scratch file removed at once.
# include() runs it in this scope: its counts are the variables count_<status>.
set(OUT "${CF_REPORT_OUT}.matrix.tmp")
include("${CMAKE_CURRENT_LIST_DIR}/misra_matrix.cmake")
file(REMOVE "${OUT}")
set(OUT "${CF_REPORT_OUT}")

set(summary "| Status | Count |\n| ------ | ----- |\n")
foreach(status IN LISTS CF_MATRIX_STATUSES)
  string(APPEND summary "| `${status}` | ${count_${status}} |\n")
endforeach()

# The record: the tool line and every line by kind.
cf_matrix_lines("${CF_REPORT_RECORD}" record_lines)
set(tool_version "")
set(nignore 0)
set(nbacklog 0)
set(ndeviation 0)
set(ntool 0)
set(detail "")
foreach(line IN LISTS record_lines)
  string(STRIP "${line}" line)
  if(line STREQUAL "" OR line MATCHES "^#")
    continue()
  endif()
  if(line MATCHES "^tool[ \t]*[|][ \t]*cppcheck[ \t]*[|][ \t]*([^ \t]+)$")
    set(tool_version "${CMAKE_MATCH_1}")
  elseif(line MATCHES "^ignore[ \t]*[|]")
    math(EXPR nignore "${nignore} + 1")
  elseif(line MATCHES "^([^|]*)[|]([^|]*)[|]([^|]*)[|]([^|]*)[|](.*)$")
    string(STRIP "${CMAKE_MATCH_1}" rule)
    string(STRIP "${CMAKE_MATCH_2}" file)
    string(STRIP "${CMAKE_MATCH_3}" count)
    string(STRIP "${CMAKE_MATCH_4}" kind)
    string(STRIP "${CMAKE_MATCH_5}" reason)
    if(kind STREQUAL "backlog")
      math(EXPR nbacklog "${nbacklog} + 1")
    elseif(kind STREQUAL "deviation" OR kind STREQUAL "tool")
      if(kind STREQUAL "deviation")
        math(EXPR ndeviation "${ndeviation} + 1")
      else()
        math(EXPR ntool "${ntool} + 1")
      endif()
      string(REPLACE "|" "/" reason "${reason}")
      string(APPEND detail
             "| ${rule} | `${kind}` | `${file}` | ${count} | ${reason} |\n")
    endif()
  endif()
endforeach()
if(tool_version STREQUAL "")
  message(FATAL_ERROR "compliance_report.cmake: ${CF_REPORT_RECORD} has no "
                      "`tool | cppcheck | <version>` line")
endif()

set(report
    "# MISRA C:2012 compliance report: ConfigForge ${VERSION}\n\n"
    "- Version: ${VERSION}\n- Tag: ${TAG}\n- Commit: ${COMMIT}\n\n"
    "## What was checked\n\n"
    "- The preset `misra`, with cppcheck ${tool_version} and its MISRA "
    "addon.\n"
    "- The profile `cmake/profiles/misra.cmake`.\n"
    "- The record `docs/compliance/deviations.txt` and the inventory "
    "`docs/compliance/rules.txt` of the tagged commit, both in the "
    "source archive.\n\n"
    "## The status of the rules\n\n"
    "Directives and rules: ${total} (${ndirectives} directives, ${nrules} "
    "rules). The status of each is in `docs/compliance/Matrix.md`.\n\n"
    "${summary}\n"
    "A `clean` rule has no recorded finding for the measured profile, which is "
    "not a claim of conformance. A `not checked` rule is one the addon does "
    "not check: it is read by a person, and silence about it is "
    "not compliance.\n\n"
    "## The record by kind\n\n"
    "| Kind | Lines |\n| ---- | ----- |\n"
    "| `ignore` | ${nignore} |\n| `backlog` | ${nbacklog} |\n"
    "| `deviation` | ${ndeviation} |\n| `tool` | ${ntool} |\n\n"
    "## Deviations and tool errors\n\n"
    "| Rule | Kind | File | Count | Reason |\n"
    "| ---- | ---- | ---- | ----- | ------ |\n"
    "${detail}\n"
    "Nothing here is a certification: no qualified tool has run "
    "(docs/Compliance.md).\n")
string(CONCAT report ${report})
string(REPLACE "@SEMI@" ";" report "${report}")
string(REPLACE "@LB@" "[" report "${report}")
string(REPLACE "@RB@" "]" report "${report}")
configforge_write_lf("${CF_REPORT_OUT}" "${report}")
