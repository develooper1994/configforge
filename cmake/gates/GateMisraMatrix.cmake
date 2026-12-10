# docs/compliance/Matrix.md is the record and the rule list, regenerated; and,
# when cppcheck is on the path, the addon column of docs/compliance/rules.txt
# is the set of rules the addon dispatches a check for (D-152).
cmake_minimum_required(VERSION 3.10)

set(page "${SRC}/docs/compliance/Matrix.md")
set(fresh "${BIN}/Matrix.fresh.md")
string(
  CONCAT mismatch
         "docs/compliance/Matrix.md does not match "
         "docs/compliance/deviations.txt and docs/compliance/rules.txt: run "
         "cmake -DWRITE=docs/compliance/Matrix.md "
         "-P scripts/generate/misra_matrix.cmake")
execute_process(
  COMMAND "${CMAKE_COMMAND}" "-DOUT=${fresh}" -P
          "${SRC}/scripts/generate/misra_matrix.cmake"
  RESULT_VARIABLE rc
  ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
  message(
    FATAL_ERROR
      "scripts/generate/misra_matrix.cmake: cannot be run\n${err}${mismatch}")
endif()
file(READ "${page}" have)
file(READ "${fresh}" want)
string(REPLACE "\r" "" have "${have}")
string(REPLACE "\r" "" want "${want}")
if(NOT have STREQUAL want)
  string(REPLACE ";" "@SEMI@" have_c "${have}")
  string(REPLACE "[" "@LB@" have_c "${have_c}")
  string(REPLACE "]" "@RB@" have_c "${have_c}")
  string(REPLACE "\n" ";" have_lines "${have_c}")
  string(REPLACE ";" "@SEMI@" want_c "${want}")
  string(REPLACE "[" "@LB@" want_c "${want_c}")
  string(REPLACE "]" "@RB@" want_c "${want_c}")
  string(REPLACE "\n" ";" want_lines "${want_c}")
  set(number 0)
  set(first "")
  foreach(a b IN ZIP_LISTS have_lines want_lines)
    math(EXPR number "${number} + 1")
    if(NOT "${a}" STREQUAL "${b}")
      set(first "line ${number}: the page has `${a}`, the record gives `${b}`")
      break()
    endif()
  endforeach()
  string(REPLACE "@SEMI@" ";" first "${first}")
  string(REPLACE "@LB@" "[" first "${first}")
  string(REPLACE "@RB@" "]" first "${first}")
  message(FATAL_ERROR "${mismatch}\nfirst difference, ${first}")
endif()

# The addon column: the numbers the addon passes to executeCheck, as rules.
find_program(CF_MISRA_CPPCHECK NAMES cppcheck)
if(CF_MISRA_CPPCHECK)
  get_filename_component(real "${CF_MISRA_CPPCHECK}" REALPATH)
  get_filename_component(bindir "${real}" DIRECTORY)
  find_file(
    addon
    NAMES misra.py
    HINTS "${bindir}" "${bindir}/.."
    PATHS /usr/lib/x86_64-linux-gnu/cppcheck /usr/lib/cppcheck
          /usr/share/cppcheck /usr/local/share/Cppcheck
    PATH_SUFFIXES addons share/Cppcheck/addons share/cppcheck/addons
    NO_DEFAULT_PATH)
endif()
if(NOT CF_MISRA_CPPCHECK)
  message("gate.misramatrix: addon column not checked, no cppcheck")
  return()
endif()
if(NOT addon)
  message(
    FATAL_ERROR "gate.misramatrix: cppcheck is on the path, its misra.py is not")
endif()
file(READ "${addon}" source)
string(REGEX MATCHALL "executeCheck\\(([0-9]+)" calls "${source}")
set(dispatched "")
foreach(call IN LISTS calls)
  string(REGEX REPLACE "[^0-9]" "" number "${call}")
  math(EXPR major "${number} / 100")
  math(EXPR minor "${number} % 100")
  list(APPEND dispatched "R.${major}.${minor}")
endforeach()
list(REMOVE_DUPLICATES dispatched)

file(STRINGS "${SRC}/docs/compliance/rules.txt" rule_lines)
set(listed "")
foreach(line IN LISTS rule_lines)
  if(line MATCHES "^(R[.][0-9]+[.][0-9]+) [|] rule [|] yes$")
    list(APPEND listed "${CMAKE_MATCH_1}")
  endif()
endforeach()
set(problems "")
foreach(id IN LISTS dispatched)
  if(NOT id IN_LIST listed)
    string(APPEND problems "  ${id}: the addon dispatches it, rules.txt says no\n")
  endif()
endforeach()
foreach(id IN LISTS listed)
  if(NOT id IN_LIST dispatched)
    string(APPEND problems "  ${id}: rules.txt says yes, the addon does not\n")
  endif()
endforeach()
if(problems)
  message(
    FATAL_ERROR
      "docs/compliance/rules.txt's addon column differs from ${addon}:\n"
      "${problems}")
endif()
