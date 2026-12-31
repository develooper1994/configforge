# `configforge codec check --jobs <n>` (Q-11, D-323): the output and the exit of one job,
# byte for byte, whatever the files are.
#
#   -DCODEC=<the program>  -DWORK=<a directory of its own>
#   -DJSON=ON|OFF  -DJSONL=ON|OFF

if(NOT JSON)
  message(STATUS "skipped: json is not in this build")
  return()
endif()
file(REMOVE_RECURSE ${WORK})
file(MAKE_DIRECTORY ${WORK}/dir)

# run(<name> <arg>...): the exit, and both streams in one file, as ${name}_out.
function(run name)
  execute_process(
    COMMAND ${CODEC} check ${ARGN}
    WORKING_DIRECTORY ${WORK}
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE all
    ERROR_VARIABLE err)
  set(${name}_out "exit ${rc}\n${all}--\n${err}" PARENT_SCOPE)
endfunction()

function(same what)
  run(one ${ARGN})
  foreach(n 0 1 2 8 64)
    run(many --jobs ${n} ${ARGN})
    if(NOT many_out STREQUAL one_out)
      message(FATAL_ERROR "${what}: --jobs ${n}\n${many_out}\nis not\n${one_out}")
    endif()
  endforeach()
  set(one_out "${one_out}" PARENT_SCOPE)
endfunction()

run(threads --jobs 2 none)
if(threads_out MATCHES "this build has no threads")
  message(STATUS "skipped: no threads in this build")
  return()
endif()

set(good)
set(mixed)
string(REPEAT "[1, {\"b\": \"xyz\"}], " 400 long)
foreach(i RANGE 1 60)
  file(WRITE ${WORK}/g${i}.json "{\"a\": [${long} ${i}]}")
  list(APPEND good g${i}.json)
  list(APPEND mixed g${i}.json)
  math(EXPR kind "${i} % 6")
  if(kind EQUAL 0)
    file(WRITE ${WORK}/b${i}.json "{\"a\": [${long} ${i}}")
    list(APPEND mixed b${i}.json)
  elseif(kind EQUAL 1)
    list(APPEND mixed missing${i}.json)
  elseif(kind EQUAL 2)
    file(WRITE ${WORK}/u${i} "?? ${i}\n")
    list(APPEND mixed u${i})
  elseif(kind EQUAL 3)
    list(APPEND mixed dir)
  elseif(kind EQUAL 4)
    file(WRITE ${WORK}/z${i}.json.gz "no gzip")
    list(APPEND mixed z${i}.json.gz)
  endif()
endforeach()
same("files that hold" ${good})
if(NOT one_out MATCHES "^exit 0\ng1.json: ok\ng2.json: ok\n.*g60.json: ok\n--\n$")
  message(FATAL_ERROR "the files that hold:\n${one_out}")
endif()
same("files of every kind" ${mixed})
if(NOT one_out MATCHES "^exit 2\n.*b6.json: .*missing1.json")
  message(FATAL_ERROR "the files of every kind:\n${one_out}")
endif()
same("a format by its name" --as json ${mixed})
same("a format that is none" --as nothing ${good})
same("one file" g1.json)

# So many that --jobs 0 reads the small ones by more threads than there are processors.
set(many)
foreach(i RANGE 1 5)
  list(APPEND many ${mixed})
endforeach()
same("many files of every kind" ${many})

# One large file of JSON Lines is checked in pieces (D-336): what is wrong is found where
# one thread finds it, on a border as well, and a line that is empty is no border.
if(JSONL)
  string(REPEAT "{\"id\": 12345, \"name\": \"a service\", \"tags\": [1, 2]}\n" 1000 block)
  string(LENGTH "${block}" size)
  math(EXPR blocks "5 * 1024 * 1024 / ${size}")
  string(REPEAT "${block}" ${blocks} large)
  file(WRITE ${WORK}/whole.jsonl "${large}")
  file(WRITE ${WORK}/open.jsonl "${large}{\"id\": 1, \"id\"}\n${block}")
  file(WRITE ${WORK}/empty.jsonl "${large}\n${block}")
  file(WRITE ${WORK}/ends.jsonl "${large}\n\n")
  file(WRITE ${WORK}/lines.txt "${large}")
  # Every line empty but the objects': wherever a border falls, one is beside it.
  string(REPLACE "\n" "\n \n" apart "${large}")
  file(WRITE ${WORK}/apart.jsonl "${apart}")
  same("one large file" whole.jsonl)
  if(NOT one_out STREQUAL "exit 0\nwhole.jsonl: ok\n--\n")
    message(FATAL_ERROR "one large file:\n${one_out}")
  endif()
  same("large files, some wrong" whole.jsonl open.jsonl empty.jsonl ends.jsonl apart.jsonl)
  if(NOT one_out MATCHES "^exit 1\nwhole.jsonl: ok\nopen.jsonl: [^\n]*\nempty.jsonl: [^\n]*empty line[^\n]*\nends.jsonl: ok\napart.jsonl: [^\n]*empty line")
    message(FATAL_ERROR "large files, some wrong:\n${one_out}")
  endif()
  same("a large file by its format" --as jsonl lines.txt)
endif()

foreach(bad 65 -1 x "" 1x 99999999999)
  run(refused --jobs "${bad}" g1.json)
  if(NOT refused_out MATCHES "^exit 2\n--\ncodec: --jobs takes a number from 0 to 64")
    message(FATAL_ERROR "--jobs '${bad}':\n${refused_out}")
  endif()
endforeach()

# A pipe is read once only: the second writer that a second look would wait for
# never comes.
find_program(MKFIFO mkfifo)
find_program(SH sh)
if(UNIX AND MKFIFO AND SH)
  foreach(n 1 2)
    execute_process(COMMAND "${MKFIFO}" "${WORK}/pipe${n}" RESULT_VARIABLE rc)
    execute_process(
      COMMAND "${SH}" -c
              "printf '{' > pipe${n} & \"$0\" check --jobs ${n} --as json pipe${n} g1.json; rc=$?; wait; exit $rc"
              "${CODEC}"
      WORKING_DIRECTORY "${WORK}"
      TIMEOUT 20
      RESULT_VARIABLE rc
      OUTPUT_VARIABLE out)
    file(REMOVE "${WORK}/pipe${n}") # a package of the tree takes no pipe
    string(REPLACE "pipe${n}" "pipe" said${n} "${rc}\n${out}")
  endforeach()
  if(NOT said1 STREQUAL said2 OR NOT said1 MATCHES "^1\npipe: .*g1.json: ok")
    message(FATAL_ERROR "a pipe: one job\n${said1}\nand two\n${said2}")
  endif()
endif()
