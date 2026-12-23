# L-29: scripts/check/cwe.py against a fixture table, without a build. The
# root the table cites is written here, each thing once.
cmake_minimum_required(VERSION 3.10)
if("${PY}" STREQUAL "")
  message("check.cwe: no python, skipped")
  return()
endif()

set(root "${BIN}/root")

function(cwe_cleanup)
  file(REMOVE_RECURSE "${BIN}")
endfunction()

function(cwe expect diagnostic text)
  file(WRITE "${BIN}/Cwe.md" "${text}")
  execute_process(
    COMMAND "${PY}" "${SRC}/scripts/check/cwe.py" "${root}" --ctest
            "${FIX}/ctest.txt" --page "${BIN}/Cwe.md"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
  string(REPLACE "\r" "" err "${err}")
  string(STRIP "${err}" err)
  if(NOT rc STREQUAL expect
     OR NOT err STREQUAL "${diagnostic}"
     OR NOT out STREQUAL "")
    cwe_cleanup()
    message(
      FATAL_ERROR
        "check.cwe: expected (${expect}, '${diagnostic}'), got (${rc}, '${err}', '${out}')"
    )
  endif()
endfunction()

# The fixture with one text replaced, and the diagnostic that must follow.
function(cwe_fault from to diagnostic)
  string(REPLACE "${from}" "${to}" faulty "${fixture}")
  if(faulty STREQUAL fixture)
    cwe_cleanup()
    message(FATAL_ERROR "check.cwe: the fixture has no '${from}'")
  endif()
  cwe(1 "${diagnostic}" "${faulty}")
endfunction()

cwe_cleanup()
file(WRITE "${root}/docs/decisions/D-1.md" "# D-1\n")
file(WRITE "${root}/docs/compliance/known-weaknesses.md" "| KW-01 | a row |\n")
file(WRITE "${root}/docs/compliance/cert.txt" "ARR30-C | review | a note\n")
file(WRITE "${root}/docs/compliance/Matrix.md"
     "| R.13.5 | clean | - |\n| R.16.4 | backlog | 4 |\n")
file(WRITE "${root}/tests/proofs/proof_example.c" "\n")
file(WRITE "${root}/tests/fuzz/libfuzzer.c" "    feed_codec(\"json\", &v);\n")
file(WRITE "${root}/lib/base/src/error.c" "\"\", \"CWE-20\",\n")
file(READ "${FIX}/page.md" fixture)
string(REPLACE "\r" "" fixture "${fixture}")

cwe(0 "" "${fixture}")

# Every kind, each with a target that exists.
string(
  REPLACE
    "`design D-1`"
    "`design D-1`; `fuzz json`; `proof proof_example.c`; `weakness KW-01`; `cert ARR30-C`; `misra 13.5`; `review`"
    every "${fixture}")
cwe(0 "" "${every}")

# Each kind whose target is not there.
cwe_fault("design D-1" "design D-9999"
          "Cwe.md:8: design D-9999: no docs/decisions/D-9999.md")
cwe_fault("unit.example" "unit.absent"
          "Cwe.md:9: test unit.absent: ctest -N has no such test")
cwe_fault("design D-1" "fuzz ini"
          "Cwe.md:8: fuzz ini: tests/fuzz/libfuzzer.c feeds no such reader")
cwe_fault("design D-1" "proof proof_absent.c"
          "Cwe.md:8: proof proof_absent.c: no tests/proofs/proof_absent.c")
cwe_fault(
  "design D-1" "weakness KW-99"
  "Cwe.md:8: weakness KW-99: no such row in docs/compliance/known-weaknesses.md"
)
cwe_fault("design D-1" "cert STR30-C"
          "Cwe.md:8: cert STR30-C: no such rule in docs/compliance/cert.txt")
cwe_fault("design D-1" "misra 16.4"
          "Cwe.md:8: misra 16.4: not a clean rule in docs/compliance/Matrix.md")
cwe_fault("design D-1" "hope" "Cwe.md:8: unknown kind: hope")
cwe_fault("design D-1" "review twice"
          "Cwe.md:8: review takes no argument: review twice")
cwe_fault("design D-1" "test" "Cwe.md:8: test takes one argument: test")
cwe_fault("`design D-1`" "design D-1"
          "Cwe.md:8: not in backticks: design D-1")

# The shape of a row.
cwe_fault("input is checked" "" "Cwe.md:8: an empty cell")
cwe_fault("input is checked" "one | two"
          "Cwe.md:8: a row has four cells, this one 5")
cwe_fault("| CWE-134 |" "| CWE-x |"
          "Cwe.md:10: not CWE- and digits: CWE-x")
cwe_fault("| CWE-134 |" "| CWE-125 |" "Cwe.md:10: CWE-125 is repeated")
cwe_fault("| CWE-134 |" "| CWE-78 |"
          "Cwe.md:10: CWE-78 is not in ascending order")
cwe_fault("| 658 |" "| C |" "Cwe.md:10: Listed in: C")
cwe_fault("`grep -rn printf lib` prints nothing" "no printf"
          "Cwe.md:10: an n/a note starts with grep")

# `library` is for an id the library prints that neither list holds.
string(REPLACE "| CWE-20 | top25 |" "| CWE-20 | library |" printed
               "${fixture}")
cwe(0 "" "${printed}")
cwe_fault(
  "| 658 |" "| library |"
  "Cwe.md:10: Listed in: library, and lib/base/src/error.c has no CWE-134")

# The count, and the ids the library prints.
cwe_fault("Rows: 3." "Rows: 4." "Cwe.md:3: Rows: says 4, the table has 3")
cwe_fault("Rows: 3." "" "Cwe.md:1: no 'Rows: <n>.' line")
file(WRITE "${root}/lib/base/src/error.c" "\"CWE-20\", \"CWE-770\",\n")
cwe(1 "Cwe.md:3: CWE-770 is in lib/base/src/error.c and has no row"
    "${fixture}")

cwe_cleanup()
