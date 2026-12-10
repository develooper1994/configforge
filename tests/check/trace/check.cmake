# D-234: validate synthetic decision and CTest inventories without a build.
cmake_minimum_required(VERSION 3.10)
if("${PY}" STREQUAL "")
  message("check.trace: no python, skipped")
  return()
endif()

function(trace_cleanup)
  file(
    REMOVE
    "${BIN}/Decisions.md"
    "${BIN}/todo.txt"
    "${BIN}/Trace.md"
    "${BIN}/ctest.txt")
endfunction()

function(trace_fail diagnostic)
  trace_cleanup()
  message(FATAL_ERROR "${diagnostic}")
endfunction()

function(trace expect diagnostic)
  execute_process(
    COMMAND
      "${PY}" "${SRC}/scripts/check/trace.py" "${SRC}" --decisions
      "${BIN}/Decisions.md" --ctest "${BIN}/ctest.txt" --todo "${BIN}/todo.txt"
      --out "${BIN}/Trace.md" ${ARGN}
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
  string(STRIP "${err}" err)
  if(NOT rc STREQUAL expect
     OR NOT err STREQUAL diagnostic
     OR NOT out STREQUAL "")
    trace_fail(
      "check.trace: expected (${expect}, '${diagnostic}'), got (${rc}, '${err}', '${out}')"
    )
  endif()
endfunction()

file(MAKE_DIRECTORY "${BIN}")
file(READ "${FIX}/Decisions.md" fixture)
configure_file("${FIX}/todo.txt" "${BIN}/todo.txt" COPYONLY)
configure_file("${FIX}/ctest.txt" "${BIN}/ctest.txt" COPYONLY)
file(WRITE "${BIN}/Decisions.md" "${fixture}")
file(REMOVE "${BIN}/Trace.md")
trace(1 "D-7: CTest has no test named unit.missing" --write)
if(EXISTS "${BIN}/Trace.md")
  trace_fail("check.trace: invalid evidence wrote the output")
endif()

string(REPLACE "unit.missing" "unit.example" fixed "${fixture}")
file(WRITE "${BIN}/Decisions.md" "${fixed}")
trace(0 "")
if(EXISTS "${BIN}/Trace.md")
  trace_fail("check.trace: validation without --write wrote the output")
endif()
trace(0 "" --write)
file(READ "${BIN}/Trace.md" first)
trace(0 "" --write)
file(READ "${BIN}/Trace.md" second)
if(NOT first STREQUAL second
   OR NOT first MATCHES "3 decisions, 2 traced to tests, 1 with none, 0 to do"
   OR NOT first MATCHES "D-2 [^\n]*\n[^\n]*D-7 [^\n]*\n[^\n]*D-10 ")
  trace_fail("check.trace: wrong trace summary or row order")
endif()
string(FIND "${first}" "Exempt \\| rationale" escaped)
if(escaped LESS 0)
  trace_fail("check.trace: an embedded pipe broke the table")
endif()

file(APPEND "${BIN}/Decisions.md" "**Tests.** `unit.example`.\n")
trace(1 "D-7: duplicate **Tests.** lines")
string(REPLACE "This is a naming convention." "Too short." short "${fixed}")
file(WRITE "${BIN}/Decisions.md" "${short}")
trace(1 "D-10: none reason must have at least 12 characters")
string(REPLACE ", " "; " malformed "${fixed}")
file(WRITE "${BIN}/Decisions.md" "${malformed}")
trace(1 "D-2: malformed **Tests.** line")

file(WRITE "${BIN}/Decisions.md" "${fixed}")
file(WRITE "${BIN}/todo.txt" "D-7\n")
trace(1 "D-7: stale to-do entry (already has a **Tests.** line)")
file(APPEND "${BIN}/Decisions.md" "\n## D-8 — Not yet traced\n")
file(REMOVE "${BIN}/todo.txt")
trace(1 "D-8: missing **Tests.** line and not in the to-do list")
file(WRITE "${BIN}/todo.txt" "D-8\n")
trace(0 "" --write)
file(READ "${BIN}/Trace.md" pending)
if(NOT pending MATCHES "4 decisions, 2 traced to tests, 1 with none, 1 to do"
   OR NOT pending MATCHES "Not yet traced [^\n]*to do")
  trace_fail("check.trace: to-do decision was not rendered")
endif()

# Deliberately synthetic static Windows/MSVC inventory. It omits tests
# limited by platform, compiler or linkage, but still has the ordinary tests.
file(REMOVE "${BIN}/todo.txt")
set(scope_tests
    "`gate.cversion` [non-msvc], `gate.headers` [non-msvc], `gate.amalgamation` [non-msvc], `gate.install` [non-msvc-unix], `doctor.action` [unix-bash], `check.warning_flags` [native-gnu-warnings], `python.binding` [shared-python-ini], `unit.test_c11` [c-eleven-nonportable]"
)
file(
  WRITE "${BIN}/Decisions.md"
  "## D-8 — Platform evidence
**Tests.** `unit.example`, ${scope_tests}.
")
trace(0 "" --scopes= --write)
file(READ "${BIN}/Trace.md" windows)

# A manual invocation is strict unless configured predicates are supplied.
trace(
  1
  "D-8: CTest has no test named gate.cversion
D-8: CTest has no test named gate.headers
D-8: CTest has no test named gate.amalgamation
D-8: CTest has no test named gate.install
D-8: CTest has no test named doctor.action
D-8: CTest has no test named check.warning_flags
D-8: CTest has no test named python.binding
D-8: CTest has no test named unit.test_c11")

# Existing unqualified references to limited tests retain strict semantics.
file(WRITE "${BIN}/Decisions.md"
     "## D-8 — Platform evidence\n**Tests.** `gate.headers`.\n")
trace(1 "D-8: CTest has no test named gate.headers" --scopes=)
file(WRITE "${BIN}/Decisions.md"
     "## D-8 — Platform evidence\n**Tests.** `unit.example`, ${scope_tests}.\n")

# An applicable Bash test is required even if absent from the inventory.
trace(1 "D-8: CTest has no test named doctor.action" --scopes=unix-bash)
trace(1 "D-8: CTest has no test named check.warning_flags"
      --scopes=native-gnu-warnings)
trace(1 "D-8: CTest has no test named python.binding"
      --scopes=shared-python-ini)
trace(1 "D-8: CTest has no test named unit.test_c11"
      --scopes=c-eleven-nonportable)
file(
  APPEND "${BIN}/ctest.txt"
  "
  Test  #3: gate.cversion
  Test  #4: gate.headers
  Test  #5: gate.amalgamation
  Test  #6: gate.install
  Test  #7: doctor.action
  Test  #8: check.warning_flags
  Test  #9: python.binding
  Test #10: unit.test_c11
")
trace(
  0
  ""
  --scopes=non-msvc,non-msvc-unix,unix-bash,native-gnu-warnings,shared-python-ini,c-eleven-nonportable
  --write)
file(READ "${BIN}/Trace.md" unix)
if(NOT windows STREQUAL unix OR NOT unix MATCHES "doctor.action")
  trace_fail("check.trace: platform evidence was rendered differently by lane")
endif()

# A scope tag cannot be borrowed by an arbitrary name, including misspells.
file(
  WRITE "${BIN}/Decisions.md"
  "## D-8 — Platform evidence
**Tests.** `gate.header` [non-msvc].
")
trace(1 "D-8: scope [non-msvc] is not allowed for gate.header" --scopes=)
file(
  WRITE "${BIN}/Decisions.md"
  "## D-8 — Platform evidence
**Tests.** `gate.headers` [unix-bash].
")
trace(1 "D-8: scope [unix-bash] is not allowed for gate.headers" --scopes=)
file(
  WRITE "${BIN}/Decisions.md"
  "## D-8 — Platform evidence
**Tests.** `doctor.action` [anything].
")
trace(1 "D-8: scope [anything] is not allowed for doctor.action" --scopes=)
file(
  WRITE "${BIN}/Decisions.md"
  "## D-8 — Platform evidence
**Tests.** `unit.absent`, `doctor.action` [unix-bash].
")
trace(1 "D-8: CTest has no test named unit.absent" --scopes=)
# Unix report evidence is required where the transport tests are registered.
file(WRITE "${BIN}/Decisions.md"
     "## D-229 — Platform report channel\n**Tests.** `doctor.pull` [unix-doctor-report], `doctor.pull.tcp` [unix-doctor-report].\n")
trace(0 "" --scopes=)
trace(1 "D-229: CTest has no test named doctor.pull
D-229: CTest has no test named doctor.pull.tcp" --scopes=unix-doctor-report)
file(APPEND "${BIN}/ctest.txt" "  Test #11: doctor.pull\n")
trace(1 "D-229: CTest has no test named doctor.pull.tcp" --scopes=unix-doctor-report)
file(APPEND "${BIN}/ctest.txt" "  Test #12: doctor.pull.tcp\n")
trace(0 "" --scopes=unix-doctor-report)

file(
  WRITE "${BIN}/Decisions.md"
  "## D-75 — Compiler refusal\n**Tests.** `unit.refused.key1.cxx11` [cxx-eleven], `unit.refused.define1.c11` [c-eleven-nonportable].\n"
)
trace(0 "" --scopes=)
trace(1 "D-75: CTest has no test named unit.refused.key1.cxx11"
      --scopes=cxx-eleven)
trace(1 "D-75: CTest has no test named unit.refused.define1.c11"
      --scopes=c-eleven-nonportable)
file(APPEND "${BIN}/ctest.txt"
     "  Test #13: unit.refused.key1.cxx11\n  Test #14: unit.refused.define1.c11\n")
trace(0 "" --scopes=cxx-eleven,c-eleven-nonportable)
# The ordinary trace gate is not registered under none-bare. Its hosted
# preset separately runs the exact witness with noTestsAction=error.
file(
  WRITE "${BIN}/Decisions.md"
  "## D-231 — Platform capability\n**Tests.** `platform.freestanding` [none-bare].\n"
)
trace(0 "" --scopes=)
trace(1 "D-231: CTest has no test named platform.freestanding" --scopes=none-bare)
file(APPEND "${BIN}/ctest.txt" "  Test #15: platform.freestanding\n")
trace(0 "" --scopes=none-bare)

trace_cleanup()
