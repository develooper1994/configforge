# Compressed files through the tool: read, and refused by --no-unpack (Y-19),
# and written, by --compress or the extension of --out (Y-20).
#
#   -DCODEC=<the program>  -DDATA=<the fixtures>  -DTOML=ON|OFF
#   -DCOMPRESS=ON|OFF  -DZLIB=ON|OFF  -DEMIT=ON|OFF
#   -DWORK=<a directory to write in>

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
  if(EMIT)
    packed_case(2 "^$" "CF_WITH_COMPRESS" format utf8.toml --compress gzip)
    # Never plain bytes under a compression's name.
    file(MAKE_DIRECTORY "${WORK}")
    foreach(ext gz zst zstd xz lz4 GZ)
      packed_case(2 "^$" "out.toml.${ext}: this build has no compression"
                  format utf8.toml --out "${WORK}/out.toml.${ext}")
      if(EXISTS "${WORK}/out.toml.${ext}")
        message(FATAL_ERROR "plain bytes were written as out.toml.${ext}")
      endif()
    endforeach()
    packed_case(0 "^$" "-" format utf8.toml --out "${WORK}/gz.toml")
  endif()
  return()
endif()

# Refused by the flag, whether or not the method is in the build.
foreach(command detect check dump)
  packed_case(1 "^$" "app.toml.gz is compressed and --no-unpack takes none"
              ${command} app.toml.gz --no-unpack)
endforeach()
# The flag says nothing of a file that is not compressed.
packed_case(0 "^toml \\(extension\\)\n$" "^$" detect utf8.toml --no-unpack)
# textconv and recode take the bytes as they are.
packed_case(0 "-" "cannot tell the format of app.toml.gz" textconv app.toml.gz)
if(EMIT)
packed_case(2 "^$" "no compression called 'lz4'; gzip or zstd" format utf8.toml
            --compress lz4)
# xz and lz4 are read and not written: never plain bytes under their names.
packed_case(2 "^$" "app.toml.xz: xz is read and not written; gzip or zstd"
            format utf8.toml --out "${WORK}/app.toml.xz")
if(EXISTS "${WORK}/app.toml.xz")
  message(FATAL_ERROR "a file was written under a name that is only read")
endif()
endif()

if(NOT ZLIB AND NOT INFLATE)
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

if(NOT EMIT OR NOT JSON OR NOT ZLIB)
  return()
endif()
file(MAKE_DIRECTORY "${WORK}")

# Written: named, or told by the extension, and then said. The same bytes each
# time, which read back as what was converted.
packed_case(0 "port = 8080\n" "-" format app.toml.gz)
packed_case(
  0
  "^$"
  "codec: packing as gzip by the extension\n$"
  convert
  app.toml.gz
  --to
  json
  --out
  "${WORK}/packed.json.gz")
packed_case(
  0
  "^$"
  "-"
  convert
  app.toml.gz
  --to
  json
  --compress
  gzip
  --out
  "${WORK}/named.json")
packed_case(0 "^gzip, then json" "^$" detect "${WORK}/packed.json.gz")
packed_case(0 "\tint\t8080\n" "^$" dump "${WORK}/named.json")
file(SHA256 "${WORK}/packed.json.gz" first)
file(SHA256 "${WORK}/named.json" second)
if(NOT first STREQUAL second)
  message(FATAL_ERROR "the same document packed twice is not the same bytes")
endif()
file(REMOVE "${WORK}/packed.json.gz" "${WORK}/named.json")
