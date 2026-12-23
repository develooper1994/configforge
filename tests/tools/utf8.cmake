# Each program takes a path no code page of Windows holds whole: given on its
# command line, read, and written where it writes one.
#
#   -DWORK=<a directory of its own>  -DEMIT=ON|OFF  and -DCODEC, -DDIFF, -DDOCTOR, -DGEN,
#   -DQUERY, -DFRONT: the programs that are built
cmake_minimum_required(VERSION 3.10)
file(REMOVE_RECURSE "${WORK}")
set(dir "${WORK}/dizin-ğ-日本")
file(MAKE_DIRECTORY "${dir}")
set(name "ayar-ü-語")
file(WRITE "${dir}/${name}.json" "{\"port\": 8080}\n")
file(
  WRITE "${dir}/${name}.schema.json"
  "{\"type\": \"object\", \"properties\": {\"port\": {\"type\": \"integer\"}}}\n"
)
file(WRITE "${dir}/${name}.sql" "SELECT value FROM d WHERE path = 'port'\n")
file(READ "${CMAKE_CURRENT_LIST_DIR}/../doctor/unread_a.json" report)
file(WRITE "${dir}/${name}.report" "${report}")
file(WRITE "${dir}/${name}.txt" "CFD010 error\n")
file(WRITE "${dir}/${name}.base" "CFD010 user-file\n")

# utf8(<name> <text its output holds, or ""> <command>...)
function(utf8 what needle)
  execute_process(
    COMMAND ${ARGN}
    WORKING_DIRECTORY "${dir}"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
  string(FIND "${out}" "${needle}" at)
  if(NOT rc EQUAL 0 OR (at EQUAL -1 AND NOT needle STREQUAL ""))
    message(FATAL_ERROR "${what}: exit ${rc}\n${out}${err}")
  endif()
  message("${what}: read")
endfunction()

function(utf8_written what file needle)
  if(NOT EXISTS "${dir}/${file}")
    message(FATAL_ERROR "${what}: it did not write ${file}")
  endif()
  file(READ "${dir}/${file}" text)
  string(FIND "${text}" "${needle}" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "${what}: ${file} holds\n${text}")
  endif()
endfunction()

if(CODEC)
  utf8(
    codec
    "port"
    "${CODEC}"
    dump
    "${name}.json")
endif()
if(DIFF)
  utf8(
    diff
    ""
    "${DIFF}"
    "${name}.json"
    "${dir}/${name}.json")
endif()
if(DOCTOR)
  utf8(
    doctor
    ""
    "${DOCTOR}"
    lint
    "${name}.report"
    --severity
    "${name}.txt"
    --baseline
    "${name}.base")
endif()
if(GEN AND EMIT)
  foreach(way new over)
    utf8(
      "gen build, ${way}"
      ""
      "${GEN}"
      build
      --schema
      "${name}.schema.json"
      --source
      "${name}.json=user-file"
      --target
      json
      --out
      "${name}.out")
    utf8_written("gen build, ${way}" "${name}.out" 8080)
  endforeach()
endif()
if(QUERY)
  utf8(
    query
    8080
    "${QUERY}"
    --source
    "d=${name}.json"
    "${name}.sql")
endif()
if(FRONT AND CODEC)
  utf8(
    front
    "port"
    "${FRONT}"
    codec
    dump
    "${name}.json")
endif()
file(REMOVE_RECURSE "${WORK}")
