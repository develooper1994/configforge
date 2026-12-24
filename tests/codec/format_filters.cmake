cmake_minimum_required(VERSION 3.10)

function(run want)
  execute_process(
    COMMAND "${CODEC}" ${ARGN}
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
  if(NOT rc STREQUAL "${want}")
    message(FATAL_ERROR "${ARGN}: exit ${rc}, expected ${want}: ${err}")
  endif()
  set(out
      "${out}"
      PARENT_SCOPE)
  set(err
      "${err}"
      PARENT_SCOPE)
endfunction()

run(0 formats)
set(plain "${out}")
run(0 list)
if(NOT out STREQUAL plain OR out MATCHES "capnproto|#")
  message(FATAL_ERROR "list changed unfiltered output")
endif()

run(0
    list
    --tag
    binary
    --tag
    text)
if(NOT out STREQUAL "")
  message(FATAL_ERROR "default match must require both tags")
endif()
run(0
    list
    --tag
    binary
    --tag
    text
    --match
    any)
if(NOT out STREQUAL plain)
  message(FATAL_ERROR "every built-in codec must be binary or text")
endif()
run(0
    list
    --tag
    binary
    --tag
    length-prefixed
    --show-tags)
if(CBOR)
  if(NOT out MATCHES "^cbor .*#binary .*#length-prefixed" OR out MATCHES
                                                             "\n[^\n]")
    message(FATAL_ERROR "CBOR tags not matched: ${out}")
  endif()
elseif(NOT out STREQUAL "")
  message(FATAL_ERROR "disabled CBOR is not an installed codec")
endif()
run(0
    list
    --tag
    text
    --support
    read
    --support
    write)
if(NOT EMIT)
  if(NOT out STREQUAL "")
    message(FATAL_ERROR "emit-disabled build advertised a writer")
  endif()
elseif(JSON AND NOT out MATCHES "(^|\n)json ")
  message(FATAL_ERROR "JSON writer missing")
endif()
run(0
    list
    --support
    planned
    --tag
    schema-required
    --tag
    fixed-width
    --format
    markdown
    --show-tags)
if(NOT out MATCHES "Format.*Tags"
   OR NOT out MATCHES "capnproto.*planned.*#schema-required.*#fixed-width")
  message(FATAL_ERROR "planned schema codec not found: ${out}")
endif()
run(0
    list
    --support
    planned
    --tag
    text)
if(NOT out STREQUAL "")
  message(FATAL_ERROR "planned binary codec matched tag text")
endif()
run(2 list --tag nonexistent)
if(NOT out STREQUAL "" OR NOT err MATCHES "unknown format tag")
  message(FATAL_ERROR "unknown tags need a diagnostic and no rows")
endif()
run(2 list --tag)
run(2
    list
    --support
    planned
    --support
    read)
run(2 list --match whatever)
