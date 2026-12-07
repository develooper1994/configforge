# The jq filters of docs/Doctor.md, "Drawing a report's references", run
# on a fixture report: what they print is tests/doctor/graph.expected.
# The filters are read from the page, so the page cannot drift from the
# test. Where jq is not installed (no CI image has it) the test says so
# and passes.
#
# Needs -DSOURCE_DIR=<repository> -DWORK=<the fixture directory>;
# -DPAGE=<file> reads the filters from another page.

find_program(JQ jq)
if(NOT JQ)
  message(STATUS "skipped: jq is not installed")
  return()
endif()

if(NOT PAGE)
  set(PAGE "${SOURCE_DIR}/docs/Doctor.md")
endif()
file(READ "${PAGE}" page)

set(names
    dot-references
    mermaid-references
    dot-renames
    mermaid-renames
    dot-sources
    mermaid-sources)
set(got "")
foreach(name IN LISTS names)
  # The block "```jq" whose first line is "# <name>".
  string(FIND "${page}" "```jq\n# ${name}\n" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "graph_jq: no filter '${name}' in ${PAGE}")
  endif()
  string(SUBSTRING "${page}" ${at} -1 rest)
  string(LENGTH "```jq\n" skip)
  string(SUBSTRING "${rest}" ${skip} -1 rest)
  string(FIND "${rest}" "\n```" end)
  string(SUBSTRING "${rest}" 0 ${end} program)
  file(WRITE "${WORK}/cf_fx_${name}.jq" "${program}\n")
  execute_process(
    COMMAND ${JQ} -r -f "${WORK}/cf_fx_${name}.jq"
            "${WORK}/cf_fx_graph.json"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
  file(REMOVE "${WORK}/cf_fx_${name}.jq")
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "graph_jq: ${name}: jq exited ${rc}: ${err}")
  endif()
  string(APPEND got "== ${name}\n${out}")
endforeach()

file(READ "${SOURCE_DIR}/tests/doctor/graph.expected" want)
if(NOT got STREQUAL want)
  message(FATAL_ERROR "graph_jq: the filters print:\n${got}\nexpected:\n${want}")
endif()
message(STATUS "graph_jq: six filters, output as expected")
