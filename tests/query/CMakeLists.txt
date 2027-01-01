# configforge-query (Y-43, D-246): the pilot, its refusals and limits, and
# the node view's paths. Registered when configforge_query is present.
add_executable(query_make_db make_db.c)
target_link_libraries(query_make_db PRIVATE configforge_query_sqlite)
set_target_properties(
  query_make_db
  PROPERTIES C_STANDARD 90
             C_STANDARD_REQUIRED ON
             C_EXTENSIONS OFF)
configforge_apply_warnings(query_make_db)
configforge_apply_analysis(query_make_db)

add_executable(query_path_test path_test.c
                               ${CMAKE_SOURCE_DIR}/tools/query/node_view.c
                            ${CMAKE_SOURCE_DIR}/tools/node_path.c)
target_link_libraries(query_path_test PRIVATE configforge)
target_include_directories(query_path_test
                           PRIVATE ${CMAKE_SOURCE_DIR}/tools/query)
target_compile_definitions(query_path_test PRIVATE CF_INTERNAL_API=1)
set_target_properties(
  query_path_test
  PROPERTIES C_STANDARD 90
             C_STANDARD_REQUIRED ON
             C_EXTENSIONS OFF)
configforge_apply_warnings(query_path_test)
configforge_apply_analysis(query_path_test)

add_test(NAME query.path COMMAND query_path_test
                                 ${CMAKE_CURRENT_SOURCE_DIR}/data/paths.yaml)

add_test(
  NAME query.pilot
  COMMAND
    ${CMAKE_COMMAND} -DQUERY=$<TARGET_FILE:configforge_query>
    -DMAKE_DB=$<TARGET_FILE:query_make_db>
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/pilot_work -DPQ=${CF_WITH_PQ}
    -DYAML=${CF_WITH_YAML}
    -DTOML=${CF_WITH_TOML} -DCBOR=${CF_WITH_CBOR} -DJSON_READER=${CF_WITH_JSON}
    -P ${CMAKE_CURRENT_SOURCE_DIR}/pilot.cmake)

# Q-14-m: a statement as a C function; what the tool wrote is compiled here.
if(CF_WITH_YAML AND CF_WITH_REAL)
  add_executable(query_emit_c_test emit_c_test.c)
  target_link_libraries(query_emit_c_test PRIVATE configforge)
  set_target_properties(
    query_emit_c_test
    PROPERTIES C_STANDARD 90
               C_STANDARD_REQUIRED ON
               C_EXTENSIONS OFF)
  configforge_apply_warnings(query_emit_c_test)
  configforge_apply_analysis(query_emit_c_test)
  add_test(
    NAME query.emit_c
    COMMAND
      ${CMAKE_COMMAND} -DQUERY=$<TARGET_FILE:configforge_query>
      -DBUSY=$<TARGET_FILE:query_emit_c_test>
      -DDATA=${CMAKE_CURRENT_SOURCE_DIR}/data
      -DWORK=${CMAKE_CURRENT_BINARY_DIR}/emit_c_work -P
      ${CMAKE_CURRENT_SOURCE_DIR}/emit_c.cmake)
endif()

# Q-8: a document changed by UPDATE.
add_test(
  NAME query.update
  COMMAND
    ${CMAKE_COMMAND} -DQUERY=$<TARGET_FILE:configforge_query>
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/update_work
    # libyaml and libfyaml read YAML with no editor beside them.
    "-DYAML=$<AND:$<BOOL:${CF_WITH_YAML}>,$<NOT:$<OR:$<BOOL:${_CF_YAML_LIBYAML}>,$<BOOL:${_CF_YAML_LIBFYAML}>>>>"
    -DTOML=${CF_WITH_TOML} -DJSON=${CF_WITH_JSON} -DINI=${CF_WITH_INI}
    -P ${CMAKE_CURRENT_SOURCE_DIR}/update.cmake)

# Q-13: a table of a SQLite database changed by UPDATE.
add_test(
  NAME query.update_db
  COMMAND
    ${CMAKE_COMMAND} -DQUERY=$<TARGET_FILE:configforge_query>
    -DMAKE_DB=$<TARGET_FILE:query_make_db>
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/update_db_work -P
    ${CMAKE_CURRENT_SOURCE_DIR}/update_db.cmake)

# Q-9: many files as one table.
add_test(
  NAME query.files
  COMMAND
    ${CMAKE_COMMAND} -DQUERY=$<TARGET_FILE:configforge_query>
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/files_work -DYAML=${CF_WITH_YAML}
    -DTOML=${CF_WITH_TOML} -DJSON=${CF_WITH_JSON}
    -P ${CMAKE_CURRENT_SOURCE_DIR}/files.cmake)

# Q-4: a database, or a script of SQL, as a document, and the documents that
# `convert --to sql` made a script of, back.
add_test(
  NAME query.document
  COMMAND
    ${CMAKE_COMMAND} -DQUERY=$<TARGET_FILE:configforge_query>
    -DCODEC=$<TARGET_FILE:configforge_codec>
    -DMAKE_DB=$<TARGET_FILE:query_make_db>
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/document_work -DYAML=${CF_WITH_YAML}
    -DTOML=${CF_WITH_TOML} -DCBOR=${CF_WITH_CBOR} -DJSON=${CF_WITH_JSON}
    -DDATA=${CMAKE_SOURCE_DIR}/tests/codec/data
    -P ${CMAKE_CURRENT_SOURCE_DIR}/document.cmake)

# Y-44: the other side of --emit-sql standard, and query.replay.
add_executable(query_replay replay.c ${CMAKE_SOURCE_DIR}/tools/query/source.c
                            ${CMAKE_SOURCE_DIR}/tools/query/documents.c
                            ${CMAKE_SOURCE_DIR}/tools/query/lite.c
                            ${CMAKE_SOURCE_DIR}/tools/query/node_view.c
                            ${CMAKE_SOURCE_DIR}/tools/node_path.c)
target_link_libraries(query_replay PRIVATE configforge configforge_query_sqlite)
target_include_directories(query_replay PRIVATE ${CMAKE_SOURCE_DIR}/tools/query)
target_compile_definitions(query_replay PRIVATE CF_INTERNAL_API=1)
set_target_properties(
  query_replay
  PROPERTIES C_STANDARD 90
             C_STANDARD_REQUIRED ON
             C_EXTENSIONS OFF)
configforge_apply_warnings(query_replay)
configforge_apply_analysis(query_replay)

add_test(
  NAME query.replay
  COMMAND
    ${CMAKE_COMMAND} -DQUERY=$<TARGET_FILE:configforge_query>
    -DMAKE_DB=$<TARGET_FILE:query_make_db> -DREPLAY=$<TARGET_FILE:query_replay>
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/replay_work -DYAML=${CF_WITH_YAML}
    -DTOML=${CF_WITH_TOML} -DCBOR=${CF_WITH_CBOR} -DJSON_READER=${CF_WITH_JSON}
    -P ${CMAKE_CURRENT_SOURCE_DIR}/replay.cmake)

# Y-45: against a server, which the environment names (remote.cmake).
if(CF_WITH_PQ)
  add_test(
    NAME query.remote
    COMMAND
      ${CMAKE_COMMAND} -DQUERY=$<TARGET_FILE:configforge_query>
      -DCODEC=$<TARGET_FILE:configforge_codec>
      -DWORK=${CMAKE_CURRENT_BINARY_DIR}/remote_work -DYAML=${CF_WITH_YAML} -P
      ${CMAKE_CURRENT_SOURCE_DIR}/remote.cmake)
  set_tests_properties(query.remote PROPERTIES SKIP_REGULAR_EXPRESSION
                                               "skipped: CF_TEST_PG")
endif()
