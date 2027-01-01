# `configforge codec <command> --schema <file> --message <name> --as <kind>`: a
# document read by its compiled schema (X-27, D-275). The files are those of
# scripts/check/codec_fixtures.py.
#
#   -DCODEC=<the program>  -DWORK=<a directory of its own>  -DDATA=<data>
#   -DPROTOBUF=ON|OFF  -DTHRIFT=ON|OFF  -DFLATBUFFERS=ON|OFF  -DCAPNP=ON|OFF
#   -DAVRO=ON|OFF
#   -DJSON=ON|OFF  -DEMIT=ON|OFF  -DZLIB=ON|OFF  -DINFLATE=ON|OFF
#   -DCOMPRESS=ON|OFF  -DEDIT=ON|OFF

cmake_minimum_required(VERSION 3.10)

file(REMOVE_RECURSE ${WORK})
file(MAKE_DIRECTORY ${WORK})
file(GLOB fixtures "${DATA}/*.bin" "${DATA}/*.bin.gz")
file(COPY ${fixtures} DESTINATION ${WORK})

# try(<exit> <stdout regex or -> <stderr regex or -> <command> <arg>...); its
# standard input is ${input} where that is set.
function(try expect_rc out_re err_re)
  set(from "")
  if(input)
    set(from INPUT_FILE ${WORK}/${input})
  endif()
  execute_process(
    COMMAND ${CODEC} ${ARGN}
    WORKING_DIRECTORY ${WORK} ${from}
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

set(usage "^codec: [a-z]+ <file>")
set(any "")
set(least "-2147483648")

if(NOT REAL)
  message(STATUS "skipped: the documents have reals, and CF_WITH_REAL is off")
  return()
endif()

# kind(<kind> <schema's file> <message> <the option's value>)
function(kind name file message built option)
  set(by --schema ${file}.schema.bin --message ${message} --as ${name})
  if(NOT built)
    try(2 "^$" "^codec: .*${option}" check ${name}.doc.bin ${by})
    message(STATUS "skipped: ${option} is off")
    return()
  endif()
  set(any
      ${name}
      PARENT_SCOPE)
  try(0 "^${name}.doc.bin: ok\n$" "^$" check ${name}.doc.bin ${by})
  try(0 "\ti32\tint\t${least}\n" "^$" dump ${name}.doc.bin ${by})
  try(0 "(^|\n)i32[^\n]*${least}" "^$" textconv ${name}.doc.bin ${by})
  try(1 "${name}.cut.bin: ${name}.cut.bin, byte [0-9]+: " "reason: (truncated|structure) "
      check ${name}.cut.bin ${by})
  # The document in the schema's place, and a message that is not there.
  try(2 "^$" "^codec: schema '${name}'" check ${name}.doc.bin --schema
      ${name}.doc.bin --message ${message} --as ${name})
  try(2 "^$" "^codec: schema '${name}'.*'Nobody'" check ${name}.doc.bin --schema
      ${file}.schema.bin --message Nobody --as ${name})
  # From standard input, and either answer to a field that is not known.
  set(input ${name}.doc.bin)
  try(0 "stdin[^\n]*\ti32\tint\t${least}\n" "^$" dump - ${by} --unknown skip)
  try(0 "\ti32\tint\t${least}\n" "^$" dump --unknown refuse ${by} -)
  set(input "")
  # Several files by the one schema, the options before them or after.
  try(1 "^${name}.doc.bin: ok\n${name}.cut.bin: .*\n${name}.doc.bin: ok\n$" -
      check ${by} ${name}.doc.bin ${name}.cut.bin ${name}.doc.bin)
  if(EMIT AND JSON)
    try(0 "\"i32\":${least}" - convert ${name}.doc.bin ${by} --to json --compact)
    try(0 "\"i32\": 7" - patch ${name}.doc.bin ${by} --to json --set /i32=7)
    try(0 "\"i32\": ${least}" - select ${name}.doc.bin ${by} --to json --keep /i32)
    try(0 "\"i32\": \"REDACTED\"" - redact ${name}.doc.bin ${by} --to json --mask
        /i32)
    try(0 - - split ${name}.doc.bin ${by} --part /i32=${name}.i32.json --rest
        ${name}.rest.json)
    file(READ ${WORK}/${name}.i32.json part)
    if(NOT part MATCHES "${least}")
      message(FATAL_ERROR "split: the part is '${part}'")
    endif()
    # Nothing writes these formats.
    try(2 "^$" "'${name}'|${name}" patch ${name}.doc.bin ${by} --set /i32=7)
  endif()
  if(EDIT)
    try(0 "^${least}\n$" "^$" get ${name}.doc.bin i32 ${by})
  endif()
endfunction()

kind(protobuf protobuf t.All "${PROTOBUF}" CF_WITH_PROTOBUF)
kind(thrift-binary thrift All "${THRIFT}" CF_WITH_THRIFT)
kind(thrift-compact thrift All "${THRIFT}" CF_WITH_THRIFT)
kind(flatbuffers flatbuffers app.All "${FLATBUFFERS}" CF_WITH_FLATBUFFERS)
kind(capnp capnp All "${CAPNP}" CF_WITH_CAPNP)
kind(capnp-packed capnp All "${CAPNP}" CF_WITH_CAPNP)

# Extensions, when they are asked for, and by the one format that has them (X-29).
if(PROTOBUF)
  set(d protobuf-ext.doc.bin)
  set(by --schema protobuf-ext.schema.bin --message t.ext.Top --as protobuf)
  try(1 "^${d}: ${d}, byte [0-9]+: a field numbered 1[0-9]+, which the message 'Old' does" -
      check ${d} ${by})
  try(0 "^${d}: ok\n${d}: ok\n$" "^$" check --extensions ${d} ${by} ${d})
  try(0 "\tone.\\[t.ext.trace\\]\ttext\t\"a\"\n" "^$" dump ${d} ${by} --extensions)
  try(0 "\\[t.ext.trace\\]" "^$" textconv ${d} --extensions ${by})
  if(EMIT AND JSON)
    try(0 "\"\\[t.other.trace\\]\":-1" - convert ${d} ${by} --to json --compact
        --extensions)
    set(it "/one/[t.ext.trace]")
    try(0 "\\[t.ext.trace\\]\": \"b\"" - patch ${d} ${by} --to json --extensions --set
        ${it}=b)
    try(0 - - split ${d} ${by} --extensions --part ${it}=ext.json --rest rest.json)
  endif()
  if(EDIT)
    try(0 "^g\n$" "^$" get ${d} one.host ${by} --extensions)
  endif()
endif()

# A target with a schema (W-6, D-339): the schema is its, and a source without types
# has the types of it.
if(PROTOBUF AND EMIT AND JSON)
  set(by --to protobuf --schema protobuf.schema.bin --message t.All)
  set(in --as protobuf --schema protobuf.schema.bin --message t.All)
  file(WRITE ${WORK}/w.json
       "{\"s\": \"a\", \"i32\": -5, \"level\": \"DEBUG\", \"list\": [1, 2], \"b\": true}")
  try(0 "^$" "^$" convert w.json ${by} --out w.binpb)
  try(0 "\ti32\tint\t-5\n.*\tlist.1\tint\t2\n" "^$" dump w.binpb ${in})
  try(0 "^$" "^$" convert protobuf.doc.bin ${by} --as protobuf --out again.binpb)
  try(0 "^$" "^$" convert again.binpb ${by} --as protobuf --out once.binpb)
  file(SHA256 ${WORK}/again.binpb first)
  file(SHA256 ${WORK}/once.binpb second)
  if(NOT first STREQUAL second)
    message(FATAL_ERROR "convert --to protobuf: written again, other bytes")
  endif()
  try(2 "^$" "--to protobuf is by --schema and --message" convert w.json --to protobuf)
  try(2 "^$" "one schema is read at a time" convert w.json ${by} --as capnp)
  try(2 "^$" "--compact, --rows and" convert w.json ${by} --compact)
  file(WRITE ${WORK}/w.json "{\"one\": {\"n\": \"x\"}}")
  try(1 "^$" "'one.n': its type is a whole number" convert w.json ${by} --out no.binpb)
  if(EXISTS ${WORK}/no.binpb)
    message(FATAL_ERROR "convert --to protobuf: a refused document left a file")
  endif()
  if(YAML)
    file(WRITE ${WORK}/w.yaml "i32: -5\nb: true\ns: 12\nlevel: DEBUG\nlist: [1, 2]\n")
    try(0 "^$" "^$" convert w.yaml ${by} --out y.binpb)
    try(0 "\ti32\tint\t-5\n" "^$" dump y.binpb ${in})
    try(0 "\ts\ttext\t\"12\"\n" "^$" dump y.binpb ${in})
  endif()
endif()

# And Thrift, in both of its protocols (W-7).
if(THRIFT AND EMIT AND JSON)
  file(WRITE ${WORK}/w.json
       "{\"s\": \"a\", \"i32\": -5, \"level\": \"WARN\", \"flags\": [true], \"b\": false}")
  file(WRITE ${WORK}/bad.json "{\"i32\": \"x\"}")
  foreach(kind thrift-binary thrift-compact)
    set(by --schema thrift.schema.bin --message All)
    try(0 "^$" "^$" convert w.json --to ${kind} ${by} --out w.thrift)
    try(0 "\ti32\tint\t-5\n.*\tflags.0\tbool\ttrue\n" "^$" dump w.thrift ${by} --as
        ${kind})
    try(1 "^$" "'i32': its type is a whole number" convert bad.json --to ${kind} ${by})
  endforeach()
endif()

# FlatBuffers (W-9).
if(FLATBUFFERS AND EMIT AND JSON)
  set(by --schema flatbuffers.schema.bin --message app.All)
  file(WRITE ${WORK}/w.json "{\"s\": \"a\", \"i32\": -5, \"level\": \"Warn\", \"flags\": [true]}")
  try(0 "^$" "^$" convert w.json --to flatbuffers ${by} --out w.fb)
  try(0 "\ti32\tint\t-5\n.*\tflags.0\tbool\ttrue\n" "^$" dump w.fb ${by} --as
      flatbuffers)
  file(WRITE ${WORK}/bad.json "{\"i32\": \"x\"}")
  try(1 "^$" "'i32': its type is a whole number" convert bad.json --to flatbuffers ${by})
endif()

# Cap'n Proto, as it is and packed (W-9).
if(CAPNP AND EMIT AND JSON)
  file(WRITE ${WORK}/w.json
       "{\"s\": \"a\", \"i32\": -5, \"level\": \"info\", \"flags\": [true], \"on\": false}")
  file(WRITE ${WORK}/bad.json "{\"i32\": \"x\"}")
  foreach(kind capnp capnp-packed)
    set(by --schema capnp.schema.bin --message All)
    try(0 "^$" "^$" convert w.json --to ${kind} ${by} --out w.capnp)
    try(0 "\ti32\tint\t-5\n.*\tflags.0\tbool\ttrue\n" "^$" dump w.capnp ${by} --as
        ${kind})
    try(1 "^$" "'i32': its type is a whole number" convert bad.json --to ${kind} ${by})
  endforeach()
endif()

# Avro makes its schema of the document (W-8, D-340): --schema is the input's.
if(AVRO AND EMIT AND JSON)
  file(WRITE ${WORK}/w.json "{\"port\":80,\"hosts\":[{\"n\":\"a\"},{\"n\":null}]}")
  try(0 "^$" "^$" convert w.json --to avro --out w.avro)
  try(0 "^{\"port\":80,\"hosts\":\\[{\"n\":\"a\"},{\"n\":null}\\]}\n?$" "^$" convert w.avro --to
      json --compact)
  try(2 "^$" "--compact, --rows and" convert w.json --to avro --compact)
  try(2 "^$" "is written by codec convert --to alone" patch w.avro --set /port=7)
  file(WRITE ${WORK}/bad.json "{\"a-b\": 1}")
  try(1 "^$" "'a-b': the top of an Avro file is a record" convert bad.json --to avro --out
      no.avro)
  if(EXISTS ${WORK}/no.avro)
    message(FATAL_ERROR "convert --to avro: a refused document left a file")
  endif()
  if(PROTOBUF)
    try(0 "^$" "^$" convert protobuf.doc.bin --as protobuf --schema protobuf.schema.bin
        --message t.All --to avro --out p.avro)
    try(0 "\ti32\tint\t" "^$" dump p.avro)
  endif()
endif()

# A compressed document is unpacked first; the schema is taken as it is.
if(PROTOBUF AND COMPRESS AND (ZLIB OR INFLATE))
  set(by --message t.All --as protobuf)
  try(0 "ok\n$" "^$" check protobuf.doc.bin.gz --schema protobuf.schema.bin ${by})
  try(2 "^$" "^codec: schema 'protobuf'" check protobuf.doc.bin --schema
      protobuf.doc.bin.gz ${by})
endif()

# The options go together, once each, with a value each.
set(d protobuf.doc.bin)
set(s --schema protobuf.schema.bin)
set(m --message t.All)
set(a --as protobuf)
foreach(
  command
  "check;${d}"
  "dump;${d}"
  "textconv;${d}"
  "get;${d};i32"
  "convert;${d};--to;json"
  "split;${d};--part;/i32=x.json"
  "patch;${d};--set;/i32=1"
  "select;${d};--keep;/i32"
  "redact;${d};--mask;/i32")
  list(GET command 0 name)
  if(name MATCHES "^(convert|split|patch|select|redact)$" AND NOT EMIT)
    continue()
  endif()
  if(name STREQUAL "get" AND NOT EDIT)
    continue()
  endif()
  set(re "^codec: (codec )?${name} <file>")
  try(2 "^$" "${re}" ${command} ${s})
  try(2 "^$" "${re}" ${command} ${m})
  try(2 "^$" "${re}" ${command} ${s} ${m})
  try(2 "^$" "${re}" ${command} ${s} ${a})
  try(2 "^$" "${re}" ${command} ${m} ${a})
  try(2 "^$" "${re}" ${command} ${a} --unknown skip)
  try(2 "^$" "${re}" ${command} ${a} --extensions)
  try(2 "^$" "${re}" ${command} ${s} ${m} --as capnp --extensions)
  try(2 "^$" "${re}" ${command} ${s} ${s} ${m} ${a})
  try(2 "^$" "${re}" ${command} ${s} ${m} ${m} ${a})
  try(2 "^$" "${re}" ${command} ${s} ${m} ${a} --unknown skip --unknown skip)
  try(2 "^$" "${re}" ${command} ${s} ${m} ${a} --unknown maybe)
  try(2 "^$" "${re}" ${command} --schema - ${m} ${a})
  try(2 "^$" "${re}" ${command} ${m} ${a} --schema)
  try(2 "^$" "no schema format 'proto'; there are: protobuf, thrift-binary, thrift-c"
      ${command} ${s} ${m} --as proto)
  try(2 "^$" "^codec: cannot read none.bin\n" ${command} --schema none.bin ${m} ${a})
endforeach()

# What is about a format that is not known, or writes the document's own, has none.
foreach(command "detect;${d}" "format;${d};${a}" "set;${d};i32;1;${a}"
                "unset;${d};i32;${a}" "uncomment;${d};${a}" "combine;${d};${d}")
  try(2 "^$" - ${command} ${s} ${m})
endforeach()
