# One program of the whole comparison (D-281) against what every one has to say:
#
#   cmake -DPROGRAM=<whole_x> -DFILE=<its settings> -DEXPECTED=<whole.expected>
#         -DWORK=<directory> -P check.cmake
#
# whole.expected has the settings from the file alone, a line "---", and those
# with four from the environment and two from the command line over them.
cmake_minimum_required(VERSION 3.16)
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
get_filename_component(ext "${FILE}" EXT)
file(READ "${FILE}" text)
file(READ "${EXPECTED}" expected)
string(FIND "${expected}" "---\n" cut)
string(SUBSTRING "${expected}" 0 ${cut} alone)
math(EXPR cut "${cut} + 4")
string(SUBSTRING "${expected}" ${cut} -1 layered)

# run(<name> <exit status> <output, or ""> ENV <a=b>... ARGS <argument>...)
function(run name status output)
  cmake_parse_arguments(R "" "" "ENV;ARGS" ${ARGN})
  execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env ${R_ENV} "${PROGRAM}" --print ${R_ARGS}
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
  if(NOT rc STREQUAL status)
    message(SEND_ERROR "${name}: exit ${rc}, not ${status}: ${err}")
  elseif(NOT out STREQUAL output)
    file(WRITE "${WORK}/${name}.out" "${out}")
    message(SEND_ERROR "${name}: another output, in ${WORK}/${name}.out")
  elseif(status AND NOT err)
    message(SEND_ERROR "${name}: refused without a word")
  endif()
endfunction()

# changed(<name> <old> <new>): the file with one text for another.
function(changed name old new)
  string(REPLACE "${old}" "${new}" other "${text}")
  if(other STREQUAL text)
    message(FATAL_ERROR "${name}: '${old}' is not in ${FILE}")
  endif()
  file(WRITE "${WORK}/${name}${ext}" "${other}")
endfunction()

run(alone 0 "${alone}" ARGS "${FILE}")
run(layered
    0
    "${layered}"
    ENV
    "WHOLE_SERVER__PORT=9000"
    "WHOLE_LOG__LEVEL=debug"
    "WHOLE_CACHE__ENABLED=false"
    "WHOLE_DATABASE__BACKOFF=3.5"
    ARGS
    "${FILE}"
    --server.port=9001
    "--cache.policy=least used")

changed(range "8443" "70000")
run(range 3 "" ARGS "${WORK}/range${ext}")
changed(type "8443" "\"many\"")
run(type 3 "" ARGS "${WORK}/type${ext}")
string(FIND "${text}" ".0.12" at)
string(SUBSTRING "${text}" 0 ${at} half)
file(WRITE "${WORK}/syntax${ext}" "${half}")
run(syntax 3 "" ARGS "${WORK}/syntax${ext}")
run(missing 3 "" ARGS "${WORK}/missing${ext}")
run(environment 3 "" ENV "WHOLE_SERVER__PORT=70000" ARGS "${FILE}")
run(option 3 "" ARGS "${FILE}" --server.nothing=1)
