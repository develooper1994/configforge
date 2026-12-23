# `detect`, `check` and `dump` of a compressed file, and --no-unpack (Y-19).
#
#   -DCODEC=<the program>  -DDATA=<the fixtures>  -DTOML=ON|OFF
#   -DCOMPRESS=ON|OFF  -DZLIB=ON|OFF

cmake_minimum_required(VERSION 3.10)

if(NOT TOML)
  message(STATUS "skipped: toml is not in this build")
  return()
endif()

# packed_case(<exit> <stdout regex or -> <stderr regex or -> <arg>...)
function(packed_case expect_rc out_re err_re)
  execute_process(
    COMMAND ${CODEC} ${ARGN}
    WORKING_DIRECTORY ${DATA}
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
  set(shown "codec ${ARGN}\nexit ${rc}\nstdout:\n${out}\nstderr:\n${err}")
  if(NOT rc EQUAL expect_rc)
    message(FATAL_ERROR "expected exit ${expect_rc}\n${shown}")
  endif()
  if(NOT out_re STREQUAL "-" AND NOT out MATCHES "${out_re}")
    message(FATAL_ERROR "stdout does not match '${out_re}'\n${shown}")
  endif()
  if(NOT err_re STREQUAL "-" AND NOT err MATCHES "${err_re}")
    message(FATAL_ERROR "stderr does not match '${err_re}'\n${shown}")
  endif()
endfunction()

# Without the component the program knows of no compression, and a gzip file
# is a file of no format.
if(NOT COMPRESS)
  packed_case(1 - "cannot tell the format of app.toml.gz" detect app.toml.gz)
  return()
endif()

# Refused by the flag, whether or not the method is in the build.
foreach(command detect check dump)
  packed_case(1 "^$" "app.toml.gz is compressed and --no-unpack takes none"
              ${command} app.toml.gz --no-unpack)
endforeach()
# The flag says nothing of a file that is not compressed.
packed_case(0 "^toml \\(extension\\)\n$" "^$" detect utf8.toml --no-unpack)
# The writing commands and textconv take the bytes as they are.
packed_case(1 "^$" "cannot tell the format" format app.toml.gz)

if(NOT ZLIB)
  packed_case(2 "^$" "CF_WITH_ZLIB" detect app.toml.gz)
  return()
endif()

packed_case(0 "^gzip, then toml \\(extension\\)\n$" "^$" detect app.toml.gz)
packed_case(0 "^app.toml.gz: ok\n$" "^$" check app.toml.gz)
packed_case(
  0
  "\napp.toml.gz \\(gzip\\):2:[0-9]+\tserver.port\tint\t8080\n"
  "^$"
  dump
  app.toml.gz)
# One layer only, and a reason for bytes that do not unpack.
packed_case(1 "^$" "unpacks to compressed bytes again" check twice.toml.gz)
packed_case(1 "^$" "reason: unpack-corrupt" check
            ../../conformance/bombs/gzip-truncated.gz)
packed_case(1 "^$" "reason: unpack-bomb" check
            ../../conformance/bombs/gzip-1000x.gz)
