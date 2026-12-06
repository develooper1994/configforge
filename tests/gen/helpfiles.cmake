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
find_program(MAN man)
if(MAN)
  # A path works for both man-db and macOS man; BSD man has no -l flag.
  run(0 "${MAN}" -P cat "${CMAKE_CURRENT_LIST_DIR}/golden_man.1")
else()
  message(STATUS "man rendering skipped: man unavailable")
endif()
file(REMOVE_RECURSE "${WORK}")
