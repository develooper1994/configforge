# `configforge codec repair` (Q-18-m): each document of repair_cases becomes the one
# that was meant, or is refused; one that is right comes back byte for byte.
#
#   -DCODEC=<the program>  -DWORK=<a directory of its own>  -DDATA=<tests/codec/data>
#   -DJSON=ON|OFF  -DYAML=ON|OFF  -DREAL=ON|OFF  -DDOM=ON|OFF

file(REMOVE_RECURSE ${WORK})
file(MAKE_DIRECTORY ${WORK})
set(cases ${DATA}/../repair_cases)

# run(<exit> <regex of standard error, "-" for none> <arg>...): `out` is what it printed.
function(run want err)
  execute_process(
    COMMAND ${CODEC} repair ${ARGN}
    WORKING_DIRECTORY ${WORK}
    RESULT_VARIABLE rc
    OUTPUT_FILE ${WORK}/out
    ERROR_VARIABLE e)
  if(NOT "${rc}" STREQUAL "${want}")
    message(FATAL_ERROR "${ARGN}: expected exit ${want}, got ${rc}\n${e}")
  endif()
  if("${err}" STREQUAL "-")
    if(NOT "${e}" STREQUAL "")
      message(FATAL_ERROR "${ARGN}: standard error is not empty:\n${e}")
    endif()
  elseif(NOT "${e}" MATCHES "${err}")
    message(FATAL_ERROR "${ARGN}: no match for ${err} in\n${e}")
  endif()
  if(want EQUAL 2)
    file(SIZE ${WORK}/out n)
    if(NOT n EQUAL 0)
      message(FATAL_ERROR "${ARGN}: refused, and something was printed")
    endif()
  endif()
endfunction()

# same(<a file> <another>): their bytes are equal.
function(same a b)
  execute_process(COMMAND ${CMAKE_COMMAND} -E compare_files ${a} ${b}
                  RESULT_VARIABLE rc)
  if(NOT rc EQUAL 0)
    file(READ ${a} got)
    file(READ ${b} want)
    message(FATAL_ERROR "${a} is not ${b}:\n${got}\nand\n${want}")
  endif()
endfunction()

# text(<name> <bytes>): a file of WORK, with "\n" for a line end on every system.
# configure_file ends the last line, so one line alone is written as it is.
function(text name bytes)
  if(NOT bytes MATCHES "\n")
    file(WRITE ${WORK}/${name} "${bytes}")
    return()
  endif()
  file(WRITE ${WORK}/${name}.raw "${bytes}")
  configure_file(${WORK}/${name}.raw ${WORK}/${name} @ONLY NEWLINE_STYLE LF)
  file(REMOVE ${WORK}/${name}.raw)
endfunction()

# becomes(<bytes> <mended> <regex of standard error> <arg>...)
function(becomes in want err)
  text(in.json "${in}")
  text(want.json "${want}")
  run(1 "${err}" in.json ${ARGN})
  same(${WORK}/out ${WORK}/want.json)
endfunction()

# refused(<bytes> <regex of standard error> <arg>...)
function(refused in err)
  text(in.json "${in}")
  run(2 "${err}" in.json ${ARGN})
endfunction()

if(JSON)
  foreach(name missing-line-comma python-literals curly-delimiters markdown-fence)
    run(1 "${name}.in:[0-9]+:[0-9]+: " ${cases}/${name}.in --as json)
    same(${WORK}/out ${cases}/${name}.json)
  endforeach()
  run(2 "--truncated" ${cases}/truncated-array.in --as json)
  run(1 "closed" ${cases}/truncated-array.in --as json --truncated)
  same(${WORK}/out ${cases}/truncated-array.json)
  foreach(name ambiguous-inline truncated-string)
    run(2 "${name}.in:1:" ${cases}/${name}.in --as json)
    run(2 "${name}.in:1:" ${cases}/${name}.in --as json --truncated)
  endforeach()
  if(REAL) # it has one
    run(0 - ${cases}/unchanged.json)
    same(${WORK}/out ${cases}/unchanged.json)
  endif()

  # Every kind of change with its own line; each is said once and with its place.
  becomes(
    "{\n  \"a\": True\n  \"b\": {\"c\": None}\n  \"d\": 1\n}\n"
    "{\n  \"a\": true,\n  \"b\": {\"c\": null},\n  \"d\": 1\n}\n"
    "in.json:2:8: 'True' made 'true'\n.*in.json:2:12: a comma put.*in.json:3:14: 'None'.*in.json:3:19: a comma put"
  )
  becomes("{\"a\": 1\n\n\n\"b\": 2}" "{\"a\": 1,\n\n\n\"b\": 2}" ":1:8: a comma")
  # Two meanings, or none: refused with the place in the file as it is.
  refused("{\"a\": 1 \"b\": 2}" ":1:9: ")
  refused("{\"a\": 1\n2}" ":2:1: ")
  refused("{\"a\"\n\"b\": 2}" ":2:1: ")
  refused("{\"a\": 1}\n{\"b\": 2}" ":2:1: .*ended")
  refused("{\"a\": 1}\n```\n" ":2:1: ")
  refused("{\"a\": \"one\ntwo\"}" ":1:7: ")
  refused("{\"a\": “one \"two\" three”}" ":1:7: ")
  refused("{\"a\": NaN}" ":1:7: 'NaN'")
  refused("{\"a\": [1}" ":1:9: ")
  refused("{\"a\": 1,, \"b\": 2}" ":1:9: ")
  refused("" "no value")
  # What JSON5 has is that reader's, and it is said.
  refused("{\"a\": 1, }" ":1:10: ")
  # A document that was cut off: only when asked, and never through a value.
  refused("{\"a\": [1, 2" "--truncated")
  refused("{\"a\": [1, 2" ":1:11: " --truncated)
  refused("{\"a\"" ":1:2: " --truncated)
  refused("{\"a\": 1, \"b\":" ":1:13: " --truncated)
  becomes("{\"a\": [1, true" "{\"a\": [1, true]}" "closed" --truncated)
  becomes("{\"a\": [{\"b\": 1}, " "{\"a\": [{\"b\": 1}]}" "comma.*closed" --truncated)

  # --out and --write; a document that is right is not written.
  text(w.json "{\"a\": None}\n")
  text(want.json "{\"a\": null}\n")
  run(0 "'None'" w.json --out o.json)
  same(${WORK}/o.json ${WORK}/want.json)
  run(0 "'None'" w.json --write)
  same(${WORK}/w.json ${WORK}/want.json)
  run(0 - w.json --write)
  text(w.json "{\"a\": 1 2}\n")
  file(COPY ${WORK}/w.json DESTINATION ${WORK}/kept)
  run(2 ":1:9: " w.json --write)
  same(${WORK}/w.json ${WORK}/kept/w.json)
  run(2 "standard input" - --as json --write)
endif()

if(YAML AND NOT DOM)
  # Whether the widths of a tab are one document is asked of the tree.
  run(2 "yaml-tab.in:2:1: .*CF_WITH_DOM" ${cases}/yaml-tab.in --as yaml)
elseif(YAML)
  run(1 "yaml-tab.in:2:1: a tab" ${cases}/yaml-tab.in --as yaml)
  same(${WORK}/out ${cases}/yaml-tab.yaml)
  # Nothing but tabs: any width is the same document.
  text(t.yaml "a:\n\tb: 1\n\tc:\n\t\td: 2\n")
  text(want.yaml "a:\n  b: 1\n  c:\n    d: 2\n")
  run(1 "t.yaml:4:1: 2 tabs" t.yaml)
  same(${WORK}/out ${WORK}/want.yaml)
  # Beside 'c', or in it: a tab of four columns, or of eight.
  text(t.yaml "a:\n    c:\n\td: 1\n")
  run(2 "t.yaml:3:1: .*more than one" t.yaml)
  # A tab is not what is wrong.
  text(t.yaml "a: [1\nb: 2\n")
  run(2 "t.yaml:" t.yaml)
  text(t.yaml "```yaml\na: 1\n```\n")
  text(want.yaml "a: 1\n")
  run(1 "t.yaml:1:1: .*Markdown" t.yaml)
  same(${WORK}/out ${WORK}/want.yaml)
endif()

file(WRITE ${WORK}/x.toml "a = 1\n")
run(2 "JSON and YAML" x.toml)
run(2 "repair <file>")
