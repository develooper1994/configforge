# `--out` (D-127): a file is replaced whole or not at all, and what is not a
# regular file is written through; a failed write removes nothing.
cmake_minimum_required(VERSION 3.10)

file(MAKE_DIRECTORY "${WORK}")
file(WRITE "${WORK}/source.json" "{\"key\":1}\n")
file(WRITE "${WORK}/empty.txt" "")
file(WRITE "${WORK}/broken.json" "{")

function(expect_write_error target)
  execute_process(
    COMMAND "${CODEC}" ${ARGN} --out "${target}"
    WORKING_DIRECTORY "${WORK}"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
  if(NOT rc STREQUAL "2"
     OR NOT out STREQUAL ""
     OR NOT err STREQUAL "codec: cannot write ${target}\n")
    message(FATAL_ERROR "codec ${ARGN}: exit ${rc}; stdout='${out}'; stderr='${err}'")
  endif()
endfunction()

expect_write_error("empty.txt/no-file" convert source.json --to json)
expect_write_error("empty.txt/no-file" recode source.json --from windows-1254)

execute_process(
  COMMAND "${CODEC}" recode empty.txt --from windows-1254 --out empty.out
  WORKING_DIRECTORY "${WORK}"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err)
if(NOT rc STREQUAL "0"
   OR NOT out STREQUAL ""
   OR NOT err STREQUAL ""
   OR NOT EXISTS "${WORK}/empty.out")
  message(FATAL_ERROR "empty recode: exit ${rc}; stdout='${out}'; stderr='${err}'")
endif()
file(READ "${WORK}/empty.out" bytes)
if(NOT bytes STREQUAL "")
  message(FATAL_ERROR "empty recode unexpectedly wrote bytes")
endif()

# A fresh symlink under the per-test directory, never /dev/full itself.
# A short output fits in the stdio buffer, which fails when it flushes.
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux" AND EXISTS "/dev/full")
  foreach(verb convert recode)
    set(target "${verb}-full")
    file(REMOVE "${WORK}/${target}")
    execute_process(
      COMMAND "${CMAKE_COMMAND}" -E create_symlink /dev/full "${target}"
      WORKING_DIRECTORY "${WORK}"
      RESULT_VARIABLE rc)
    if(NOT rc STREQUAL "0")
      message(FATAL_ERROR "could not create the temporary output link")
    endif()
    if(verb STREQUAL "convert")
      expect_write_error("${target}" convert source.json --to json)
    else()
      expect_write_error("${target}" recode source.json --from windows-1254)
    endif()
    if(NOT IS_SYMLINK "${WORK}/${target}")
      message(FATAL_ERROR "${verb} removed its failed named output")
    endif()
    file(REMOVE "${WORK}/${target}")
  endforeach()
endif()

# sh(<name> <script>): the script in WORK, the program as $1; exit 0.
function(sh name script)
  execute_process(
    COMMAND sh -c "${script}" sh "${CODEC}"
    WORKING_DIRECTORY "${WORK}"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
  if(NOT rc STREQUAL "0")
    message(FATAL_ERROR "${name}: exit ${rc}\n${out}\n${err}")
  endif()
endfunction()

# A shell command is one string, however long.
# cmake-lint: disable=C0301
if(CMAKE_HOST_UNIX)
  file(REMOVE "${WORK}/in-place.json" "${WORK}/kept.json" "${WORK}/link.json"
       "${WORK}/real.json" "${WORK}/fifo" "${WORK}/read.json")
  # No file may grow: the write fails, and the file in place stays.
  sh(
    "a failed write keeps the file"
    "printf '{\"a\":1}\\n' > in-place.json && cp in-place.json kept.json &&
     ( trap '' XFSZ; ulimit -f 0; \"$1\" format in-place.json --out in-place.json; test $? = 2 ) &&
     cmp in-place.json kept.json && ! ls -a | grep cf-tmp")
  # A link stays a link, and the file it names is replaced.
  sh(
    "a symbolic link as --out"
    "printf old > real.json && ln -s real.json link.json &&
     \"$1\" convert source.json --to json --compact --out link.json &&
     test -h link.json && grep -q key real.json")
  # A FIFO is written through, and is still there.
  sh(
    "a FIFO as --out"
    "mkfifo fifo && { cat fifo > read.json & } &&
     \"$1\" convert source.json --to json --out fifo && wait && test -p fifo &&
     grep -q key read.json")
  sh(
    "/dev/null and /dev/stdout as --out"
    "\"$1\" convert source.json --to json --out /dev/null && test -c /dev/null &&
     \"$1\" convert source.json --to json --out /dev/stdout | grep -q key &&
     \"$1\" convert source.json --to json --out /dev/stdout > read.json && grep -q key read.json")
  file(REMOVE "${WORK}/in-place.json" "${WORK}/kept.json" "${WORK}/link.json"
       "${WORK}/real.json" "${WORK}/fifo" "${WORK}/read.json")
endif()

# Standard output that takes nothing is exit 2, said, for every command that
# prints; standard input that cannot be read is not an empty document.
if(CMAKE_HOST_UNIX AND EXISTS "/dev/full")
  foreach(args "check source.json" "detect source.json" "dump source.json"
               "textconv source.json" "textconv broken.json" "formats" "pairs"
               "--version" "recode source.json --check"
               "recode source.json --from windows-1254"
               "convert source.json --to json")
    sh("${args} > /dev/full"
       "\"$1\" ${args} > /dev/full 2> said; test $? = 2 && test $(grep -c 'standard output' said) = 1")
  endforeach()
endif()
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
  foreach(verb "check - --as json" "dump - --as json" "textconv - --as json"
               "convert - --as json --to json")
    sh("${verb} < a directory"
       "\"$1\" ${verb} < . > printed; test $? = 2 && test ! -s printed")
    sh("${verb} with no standard input"
       "\"$1\" ${verb} <&- > printed; test $? = 2 && test ! -s printed")
  endforeach()
endif()
file(REMOVE "${WORK}/said" "${WORK}/printed")
