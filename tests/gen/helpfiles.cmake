# D-119: test the generated files, then read them back with both tools.
file(MAKE_DIRECTORY "${WORK}")
set(schema "${CMAKE_CURRENT_LIST_DIR}/helpfiles.schema.json")

function(run expected)
  execute_process(
    COMMAND ${ARGN}
    WORKING_DIRECTORY "${WORK}"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
  if(NOT "${rc}" STREQUAL "${expected}")
    message(FATAL_ERROR "${ARGN}: expected exit ${expected}, got ${rc}\n${err}")
  endif()
  set(output
      "${out}"
      PARENT_SCOPE)
endfunction()

foreach(lang man sample-toml sample-yaml)
  if(lang STREQUAL "man")
    set(name man.1)
    set(extra --name myapp --env-prefix MYAPP_)
  elseif(lang STREQUAL "sample-toml")
    set(name sample.toml)
    set(extra --name "unused name")
  else()
    set(name sample.yaml)
    set(extra)
  endif()
  set(file "${WORK}/${name}")
  run(0
      "${GEN}"
      --schema
      "${schema}"
      --lang
      "${lang}"
      ${extra}
      --out
      "${file}")
  file(SHA256 "${file}" actual)
  file(SHA256 "${CMAKE_CURRENT_LIST_DIR}/golden_${name}" expected)
  if(NOT actual STREQUAL expected)
    file(READ "${file}" contents)
    message(FATAL_ERROR "${name} differs from its golden:\n${contents}")
  endif()
  if((lang STREQUAL "sample-toml" AND TOML) OR (lang STREQUAL "sample-yaml"
                                                AND YAML))
    run(0 "${CODEC}" check "${file}")
    run(0
        "${GEN}"
        check
        --schema
        "${schema}"
        "${file}")
  endif()
  file(REMOVE "${file}")
endforeach()

# The tables of a list (D-270) and of a map (D-290) are a sample of one, commented
# out: without the "# " it is a file that holds to the schema.
set(tables "${CMAKE_CURRENT_LIST_DIR}/tables.schema.json")
set(maps "${CMAKE_CURRENT_LIST_DIR}/maps.schema.json")
foreach(what tables maps)
  foreach(format toml yaml)
    run(0
        "${GEN}"
        --schema
        "${${what}}"
        --lang
        "sample-${format}")
    file(READ "${CMAKE_CURRENT_LIST_DIR}/golden_${what}.${format}" expected)
    if(NOT output STREQUAL expected)
      message(FATAL_ERROR "sample-${format} of ${what}: ${output}")
    endif()
    if((format STREQUAL "toml" AND TOML) OR (format STREQUAL "yaml" AND YAML))
      string(REPLACE "\n# " "\n" bare "\n${output}")
      file(WRITE "${WORK}/${what}.${format}" "${bare}")
      run(0
          "${GEN}"
          check
          --unknown
          reject
          --schema
          "${${what}}"
          "${WORK}/${what}.${format}")
      file(REMOVE "${WORK}/${what}.${format}")
    endif()
  endforeach()
endforeach()

# What the tables and the commands are for, and no hidden key (D-303).
set(told "${CMAKE_CURRENT_LIST_DIR}/told.schema.json")
foreach(lang man sample-toml sample-yaml)
  run(0
      "${GEN}"
      --schema
      "${told}"
      --lang
      "${lang}"
      --name
      tool)
  file(READ "${CMAKE_CURRENT_LIST_DIR}/golden_told_${lang}.txt" expected)
  if(NOT output STREQUAL expected)
    message(FATAL_ERROR "${lang} of told: ${output}")
  endif()
endforeach()
run(0
    "${GEN}"
    --schema
    "${told}"
    --lang
    c)
if(NOT output MATCHES "cf_builder_describe\\(b, \"log\", \"Where the" OR NOT output
                                                                         MATCHES
                                                                         "CF_HIDDEN")
  message(FATAL_ERROR "C of told: ${output}")
endif()

run(0
    "${GEN}"
    --schema
    "${tables}"
    --lang
    man)
if(NOT output MATCHES "srv\\.up\\.<n>\\.path\\.<n>\\.max")
  message(FATAL_ERROR "man of tables: ${output}")
endif()
run(0
    "${GEN}"
    --schema
    "${maps}"
    --lang
    man)
if(NOT output MATCHES "server\\.<name>\\.env\\.<variable>")
  message(FATAL_ERROR "man of maps: ${output}")
endif()

run(0
    "${GEN}"
    --schema
    "${schema}"
    --lang
    man)
if(output MATCHES "Environment" OR NOT output MATCHES "^\\.TH PROGRAM 1")
  message(FATAL_ERROR "man without --env-prefix: ${output}")
endif()
run(2
    "${GEN}"
    --schema
    "${schema}"
    --lang
    bash
    --env-prefix
    MYAPP_)

# Whatever ends a line for some reader ends the comment too: no line of a
# description is one of the document's own.
set(ends "${WORK}/ends.schema.json")
file(
  WRITE "${ends}"
  "{\"type\":\"object\",\"properties\":{\"n\":{\"type\":\"integer\",\"description\":"
  "\"one\\rtwo: 2\\u0085three: 3\\u2028four: 4\\u2029five: 5\\r\\nsix: 6\"},"
  "\"m\":{\"type\":\"array\",\"items\":{\"type\":\"object\",\"properties\":{\"k\":"
  "{\"type\":\"integer\",\"description\":\"one\\rtwo: 2\"}}}}}}")
foreach(lang sample-toml sample-yaml)
  run(0 "${GEN}" --schema "${ends}" --lang "${lang}")
  foreach(word "two: 2" "three: 3" "four: 4" "five: 5" "six: 6")
    if(NOT output MATCHES "\n *# ${word}\n")
      message(FATAL_ERROR "${lang}: '${word}' is no comment:\n${output}")
    endif()
  endforeach()
  if(output MATCHES "\r" OR NOT output MATCHES "\n# *# two: 2\n")
    message(FATAL_ERROR "${lang}: a member's description:\n${output}")
  endif()
endforeach()
if(CMAKE_HOST_UNIX)
  file(READ "${schema}" text)
  file(WRITE "${WORK}/a\nb.schema.json" "${text}")
  run(0 "${GEN}" --schema "${WORK}/a\nb.schema.json" --lang rust)
  if(NOT output MATCHES "a_b\\.schema\\.json")
    message(FATAL_ERROR "a file's name of two lines:\n${output}")
  endif()
endif()

find_program(MAN man)
if(MAN)
  # A path works for both man-db and macOS man; BSD man has no -l flag.
  run(0 "${MAN}" -P cat "${CMAKE_CURRENT_LIST_DIR}/golden_man.1")
else()
  message(STATUS "man rendering skipped: man unavailable")
endif()
file(REMOVE_RECURSE "${WORK}")
