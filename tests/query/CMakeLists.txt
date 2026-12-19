# configforge-query (Y-43, D-246): the pilot, its refusals and limits, and
# the node view's paths. Built only where the tool is (CF_WITH_SQLITE).
add_executable(query_make_db make_db.c)
target_link_libraries(query_make_db PRIVATE ${CF_SQLITE_LIBRARY})
target_include_directories(query_make_db PRIVATE ${CF_SQLITE_INCLUDE_DIR})
set_target_properties(
  query_make_db
  PROPERTIES C_STANDARD 90
             C_STANDARD_REQUIRED ON
             C_EXTENSIONS OFF)
configforge_apply_warnings(query_make_db)

add_executable(query_path_test path_test.c
                               ${CMAKE_SOURCE_DIR}/tools/query/node_view.c)
target_link_libraries(query_path_test PRIVATE configforge)
target_include_directories(query_path_test
                           PRIVATE ${CMAKE_SOURCE_DIR}/tools/query)
set_target_properties(
  query_path_test
  PROPERTIES C_STANDARD 90
             C_STANDARD_REQUIRED ON
             C_EXTENSIONS OFF)
configforge_apply_warnings(query_path_test)

add_test(NAME query.path COMMAND query_path_test
                                 ${CMAKE_CURRENT_SOURCE_DIR}/data/paths.yaml)

add_test(
  NAME query.pilot
  COMMAND
    ${CMAKE_COMMAND} -DQUERY=$<TARGET_FILE:configforge_query>
    -DMAKE_DB=$<TARGET_FILE:query_make_db>
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/pilot_work -DYAML=${CF_WITH_YAML}
    -DTOML=${CF_WITH_TOML} -DCBOR=${CF_WITH_CBOR} -DJSON_READER=${CF_WITH_JSON}
    -P ${CMAKE_CURRENT_SOURCE_DIR}/pilot.cmake)
