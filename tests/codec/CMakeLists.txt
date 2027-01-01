# configforge-codec: the serialization library's program. It reads
# documents and never a configuration, so each test writes its own
# inputs and needs no fixture.

# `configforge codec formats`, and docs/Formats.md's generated table held
# to it.
add_test(
  NAME codec.formats
  COMMAND
    ${CMAKE_COMMAND} -DCODEC=$<TARGET_FILE:configforge_codec>
    -DPAGE=${CMAKE_SOURCE_DIR}/docs/Formats.md -DEMIT=${CF_WITH_EMIT}
    -DJSON=${CF_WITH_JSON} -DCBOR=${CF_WITH_CBOR} -DINI=${CF_WITH_INI} -P
    ${CMAKE_CURRENT_SOURCE_DIR}/formats.cmake)

add_test(
  NAME codec.format_filters
  COMMAND
    ${CMAKE_COMMAND} -DCODEC=$<TARGET_FILE:configforge_codec>
    -DCBOR=${CF_WITH_CBOR} -DJSON=${CF_WITH_JSON} -DEMIT=${CF_WITH_EMIT} -P
    ${CMAKE_CURRENT_SOURCE_DIR}/format_filters.cmake)

# `configforge codec pairs`, and docs/Formats.md's generated tables held to
# it. The table is the same in every build.
add_test(
  NAME codec.pairs_page
  COMMAND
    ${CMAKE_COMMAND} -DCODEC=$<TARGET_FILE:configforge_codec>
    -DPAGE=${CMAKE_SOURCE_DIR}/docs/Formats.md -P
    ${CMAKE_CURRENT_SOURCE_DIR}/pairs_page.cmake)

# `detect`, `check`, `dump`, `recode` and `convert`; `convert` writes, so it
# needs the encoders (CF_WITH_EMIT, off in the minimal preset). The scripts
# write their documents in JSON, and a build without it says `skipped:`; the
# formats it has are passed as -DJSON, -DTOML, -DINI, -DCBOR and -DYAML.
set(cf_codec_scripts
    detect
    check
    dump
    depth
    jobs
    missing
    packed
    recode
    repair
    schema
    textconv
    tidy
    train)
if(CF_WITH_EMIT)
  list(APPEND cf_codec_scripts combine convert duckdb embed patch select split sql)
  if(CF_WITH_DOCEDIT)
    list(APPEND cf_codec_scripts edit)
  endif()
  if(CF_WITH_JSON)
    list(APPEND cf_codec_scripts write_output)
  endif()
endif()
foreach(script ${cf_codec_scripts})
  add_test(
    NAME codec.${script}
    COMMAND
      ${CMAKE_COMMAND} -DCODEC=$<TARGET_FILE:configforge_codec>
      -DWORK=${CMAKE_CURRENT_BINARY_DIR}/${script} -DCBOR=${CF_WITH_CBOR}
      -DKDL=${CF_WITH_KDL} -DREAL=${CF_WITH_REAL}
      -DPROTOBUF=${CF_WITH_PROTOBUF} -DTHRIFT=${CF_WITH_THRIFT}
      -DFLATBUFFERS=${CF_WITH_FLATBUFFERS} -DCAPNP=${CF_WITH_CAPNP}
      -DAVRO=${CF_WITH_AVRO}
      "-DEDIT=$<AND:$<BOOL:${CF_WITH_EMIT}>,$<BOOL:${CF_WITH_DOCEDIT}>>"
      -DMSGPACK=${CF_WITH_MSGPACK} -DBSON=${CF_WITH_BSON}
      -DUBJSON=${CF_WITH_UBJSON}
      -DSMILE=${CF_WITH_SMILE}
      -DCSV=${CF_WITH_CSV}
      -DJSONL=${CF_WITH_JSONL} -DDOM=${CF_WITH_DOM}
      -DJSON=${CF_WITH_JSON} -DTOML=${CF_WITH_TOML} -DINI=${CF_WITH_INI}
      -DYAML=${CF_WITH_YAML} -DZLIB=${CF_WITH_ZLIB}
      "-DYAML_OTHER=$<OR:$<BOOL:${_CF_YAML_LIBYAML}>,$<BOOL:${_CF_YAML_LIBFYAML}>>"
      -DINFLATE=${CF_WITH_INFLATE} -DZSTD=${CF_WITH_ZSTD}
      -DCOMPRESS=${CF_WITH_COMPRESS} -DEMIT=${CF_WITH_EMIT} -DKEY_MAX=${CF_KEY_MAX}
      -DFIXED=${CF_FIXED_LIMITS}
      -DDATA=${CMAKE_CURRENT_SOURCE_DIR}/data -P
      ${CMAKE_CURRENT_SOURCE_DIR}/${script}.cmake)
endforeach()

# The version it reports is the serialization library's.
add_test(NAME codec.version COMMAND configforge_codec --version)
set_tests_properties(
  codec.version PROPERTIES PASS_REGULAR_EXPRESSION
                           "^ConfigForge codec [0-9]+\\.[0-9]+\\.[0-9]+")

# Anything else is the usage, on stderr, exit 2.
add_test(NAME codec.usage
         COMMAND ${CMAKE_COMMAND} -DCODEC=$<TARGET_FILE:configforge_codec> -P
                 ${CMAKE_CURRENT_SOURCE_DIR}/usage.cmake)

# D-109: every document through every ordered pair of the seven writing
# formats, held to the table of what each can hold. It runs the
# converter's own code (convert_core.c) without a process, which is why it
# is a program and not a script; it needs every format the pairs name.
if(CF_WITH_EMIT
   AND CF_WITH_REAL
   AND CF_WITH_INI
   AND CF_WITH_JSON
   AND CF_WITH_TOML
   AND CF_WITH_YAML
   AND CF_WITH_CBOR
   AND CF_WITH_MSGPACK
   AND CF_WITH_BSON
   AND CF_WITH_UBJSON
   AND CF_WITH_SMILE)
  add_executable(codec_pairs pairs.c
                             ${CMAKE_SOURCE_DIR}/tools/codec/convert_core.c)
  target_include_directories(codec_pairs
                             PRIVATE ${CMAKE_SOURCE_DIR}/tools/codec)
  target_link_libraries(codec_pairs PRIVATE configforge_serialize)
  set_target_properties(
    codec_pairs
    PROPERTIES C_STANDARD 90
               C_STANDARD_REQUIRED ON
               C_EXTENSIONS OFF)
  configforge_apply_warnings(codec_pairs)
  configforge_apply_analysis(codec_pairs)
  add_test(NAME codec.pairs
           COMMAND codec_pairs --root ${CMAKE_SOURCE_DIR} --docs
                   ${CMAKE_CURRENT_SOURCE_DIR}/pairs.manifest)
endif()

# Q-2 (D-315): scripts of SQL run in SQLite, their rows held to the document.
if(CF_WITH_EMIT
   AND CF_WITH_SQLITE
   AND CF_WITH_JSON)
  add_executable(
    codec_sql_run
    sql_run.c ${CMAKE_SOURCE_DIR}/tools/codec/sql_out.c
    ${CMAKE_SOURCE_DIR}/tools/codec/sql_records.c
    ${CMAKE_SOURCE_DIR}/tools/codec/convert_core.c
    ${CMAKE_SOURCE_DIR}/tools/node_path.c)
  target_compile_definitions(codec_sql_run PRIVATE CF_INTERNAL_API=1)
  target_include_directories(
    codec_sql_run PRIVATE ${CMAKE_SOURCE_DIR}/tools/codec
                          ${CF_SQLITE_INCLUDE_DIR})
  target_link_libraries(codec_sql_run PRIVATE configforge_serialize
                                              ${CF_SQLITE_LIBRARY})
  set_target_properties(
    codec_sql_run
    PROPERTIES C_STANDARD 90
               C_STANDARD_REQUIRED ON
               C_EXTENSIONS OFF)
  configforge_apply_warnings(codec_sql_run)
  configforge_apply_analysis(codec_sql_run)
  add_test(NAME codec.sql_run COMMAND codec_sql_run)
endif()
