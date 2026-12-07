# CFD023: a key defined and read in no report of a set (Y-38, D-217).
cmake_minimum_required(VERSION 3.20)

set(here "${CMAKE_CURRENT_LIST_DIR}")

# Guarantee: run Doctor over hand-made reports; leaves rc and all (both streams).
function(doctor_run)
  execute_process(
    COMMAND ${DOCTOR} ${ARGN}
    WORKING_DIRECTORY "${here}"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
  set(rc
      "${rc}"
      PARENT_SCOPE)
  set(all
      "${out}${err}"
      PARENT_SCOPE)
endfunction()

# Guarantee: print Doctor's output with the failed expectation.
function(fail what)
  message("${all}")
  message(FATAL_ERROR "${what}")
endfunction()

# (a) read in none of three reports: one CFD023, info, for old.knob only.
doctor_run(drift unread_a.json unread_b.json unread_c.json)
string(REGEX MATCHALL "CFD023" hits "${all}")
list(LENGTH hits count)
if(NOT rc STREQUAL "0"
   OR NOT count EQUAL 1
   OR NOT all MATCHES "old[.]knob"
   OR NOT all MATCHES "defined but no report read it [(]3 report[(]s[)] given[)]")
  fail("(a) expected exit 0 and one CFD023 for old.knob, got ${rc}")
endif()

# (b) read in one of them: no finding.
doctor_run(drift unread_a.json unread_read.json unread_c.json)
if(all MATCHES "CFD023")
  fail("(b) a key read in one report is not unread")
endif()

# (c) two reports: the note, no finding.
doctor_run(drift unread_a.json unread_b.json)
if(all MATCHES "CFD023 +info" OR NOT all MATCHES "needs at least 3 reports")
  fail("(c) expected the note and no CFD023 for two reports")
endif()

# (d) one report without the reads member: the note, no finding.
doctor_run(drift unread_a.json unread_notrack.json unread_c.json)
if(all MATCHES "CFD023 +info" OR NOT all MATCHES "report 2 did not track reads")
  fail("(d) expected the note and no CFD023 for a report that tracks no reads")
endif()

# (e) a key read in all: nothing.
doctor_run(drift unread_read.json unread_read.json unread_read.json)
if(all MATCHES "CFD023")
  fail("(e) a key read in every report is not unread")
endif()

# The floor is an option.
doctor_run(drift unread_a.json unread_b.json --min-reports 2)
if(NOT all MATCHES "CFD023")
  fail("--min-reports 2: expected CFD023 from two reports")
endif()
