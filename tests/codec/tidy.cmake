# `configforge codec format --keep-comments` (Q-19-m, D-335): each document of tidy_cases
# comes out as the one beside it, with its comments, and a second run changes nothing.
#
#   -DCODEC=<the program>  -DWORK=<a directory of its own>  -DDATA=<tests/codec/data>
#   -DJSON=ON|OFF  -DYAML=ON|OFF  -DTOML=ON|OFF

file(REMOVE_RECURSE ${WORK})
file(MAKE_DIRECTORY ${WORK})
set(cases ${DATA}/../tidy_cases)

# run(<exit> <regex of standard error> <arg>...)
function(run want err)
  execute_process(
    COMMAND ${CODEC} format --keep-comments ${ARGN}
    WORKING_DIRECTORY ${WORK}
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE e)
  if(NOT "${rc}" STREQUAL "${want}" OR NOT "${e}" MATCHES "${err}")
    message(FATAL_ERROR "${ARGN}: expected exit ${want} and '${err}', got ${rc}\n${e}")
  endif()
  if(NOT want EQUAL 0 AND NOT out STREQUAL "")
    message(FATAL_ERROR "${ARGN}: refused, and something was printed")
  endif()
endfunction()

function(same a b)
  execute_process(COMMAND ${CMAKE_COMMAND} -E compare_files ${a} ${b}
                  RESULT_VARIABLE rc)
  if(NOT rc EQUAL 0)
    file(READ ${a} got)
    file(READ ${b} want)
    message(FATAL_ERROR "${a} is not ${b}:\n${got}\nand\n${want}")
  endif()
endfunction()

if(NOT DOM)
  # What came out is compared as a tree, so without one nothing is written.
  if(JSON)
    run(2 "CF_WITH_DOM" ${cases}/app.json5.in --as json5 --out none.json5)
    if(EXISTS ${WORK}/none.json5)
      message(FATAL_ERROR "refused, and a file was written")
    endif()
  endif()
  return()
endif()

set(formats)
if(JSON)
  list(APPEND formats json5)
endif()
if(TOML)
  list(APPEND formats toml)
endif()
if(YAML AND NOT YAML_OTHER)
  list(APPEND formats yaml)
endif()
foreach(f IN LISTS formats)
  run(0 "^$" ${cases}/app.${f}.in --as ${f} --out once.${f})
  same(${WORK}/once.${f} ${cases}/app.${f}.out)
  run(0 "^$" once.${f} --out twice.${f})
  same(${WORK}/twice.${f} ${WORK}/once.${f})
  # In place: a file that is tidy is not written.
  configure_file(${cases}/app.${f}.in ${WORK}/place.${f} COPYONLY)
  run(0 "^$" place.${f} --write)
  same(${WORK}/place.${f} ${WORK}/once.${f})
  file(TIMESTAMP ${WORK}/place.${f} before "%s" UTC)
  run(0 "^$" place.${f} --write)
  file(TIMESTAMP ${WORK}/place.${f} after "%s" UTC)
  if(NOT before STREQUAL after)
    message(FATAL_ERROR "place.${f} was written again")
  endif()
endforeach()

if(YAML AND NOT YAML_OTHER)
  file(WRITE ${WORK}/tab.yaml "a:\n  - b:\t1\n  -\tc\n")
  run(2 "a tab after a '-'" tab.yaml)
  file(WRITE ${WORK}/bad.yaml "a: [1\n")
  run(2 "bad.yaml" bad.yaml --write)
endif()
if(INI)
  file(WRITE ${WORK}/a.ini "[a]\nb = 1\n")
  run(2 "ini is not tidied" a.ini)
endif()
run(2 "format <file> --keep-comments" a b)
run(2 "standard input is not written back" - --write)
