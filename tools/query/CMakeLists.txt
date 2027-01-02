# configforge-query (Y-43, Y-44, D-246): one read-only SQL statement over
# documents read by ConfigForge's own readers and SQLite tables. Its SQLite
# dependency is private. Reuse the SDK store's SQLite when both need it.
if(CF_WITH_SQLITE AND CF_SQLITE_LIBRARY)
  set(query_sqlite_include "${CF_SQLITE_INCLUDE_DIR}")
  set(query_sqlite_library "${CF_SQLITE_LIBRARY}")
else()
  find_path(CF_QUERY_SQLITE_INCLUDE_DIR sqlite3.h)
  find_library(CF_QUERY_SQLITE_LIBRARY NAMES sqlite3 libsqlite3)
  if(NOT CF_QUERY_SQLITE_INCLUDE_DIR OR NOT CF_QUERY_SQLITE_LIBRARY)
    message(FATAL_ERROR "CF_BUILD_QUERY=ON needs sqlite3 (headers and library)")
  endif()
  set(query_sqlite_include "${CF_QUERY_SQLITE_INCLUDE_DIR}")
  set(query_sqlite_library "${CF_QUERY_SQLITE_LIBRARY}")
endif()
add_library(configforge_query_sqlite INTERFACE)
target_include_directories(configforge_query_sqlite SYSTEM
                           INTERFACE "${query_sqlite_include}")
target_link_libraries(configforge_query_sqlite
                      INTERFACE "${query_sqlite_library}")

# The limit SQLite may not pass came with 3.31, and Apple's header leaves it
# out: the soft one stands in. Compiled only, so that what a static library
# needs at the link does not decide it.
include(CheckSymbolExists)
set(CMAKE_REQUIRED_INCLUDES "${query_sqlite_include}")
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
check_symbol_exists(sqlite3_hard_heap_limit64 sqlite3.h CF_QUERY_HARD_HEAP)
unset(CMAKE_TRY_COMPILE_TARGET_TYPE)
unset(CMAKE_REQUIRED_INCLUDES)

add_executable(
  configforge_query
  main.c
  result_doc.c
  update.c
  update_db.c
  script.c
  whole.c
  ../codec/convert_core.c
  source.c
  documents.c
  lite.c
  push.c
  stats.c
  source_fn.c
  subset.c
  emit.c
  emit_c.c
  node_view.c
  ../node_path.c
  ../args.c)
target_compile_definitions(
  configforge_query PRIVATE $<$<BOOL:${CF_QUERY_HARD_HEAP}>:Q_HARD_HEAP=1>)
target_link_libraries(configforge_query PRIVATE ConfigForge::configforge
                                                configforge_query_sqlite)
# Y-45: a PostgreSQL table, through libpq. The tool's own option: the library
# and its profiles gain nothing from it.
option(CF_WITH_PQ "configforge query reads PostgreSQL (requires libpq)" OFF)
if(CF_WITH_PQ)
  if(NOT CF_WITH_INI)
    message(FATAL_ERROR "CF_WITH_PQ needs CF_WITH_INI: a connection's "
                        "profile is an INI file")
  endif()
  find_package(PostgreSQL)
  if(NOT PostgreSQL_FOUND)
    message(FATAL_ERROR "CF_WITH_PQ needs libpq: install it (libpq-dev, "
                        "brew install libpq) or turn the option off")
  endif()
  target_sources(configforge_query PRIVATE pg.c resolve.c)
  target_compile_definitions(configforge_query PRIVATE CF_WITH_PQ=1)
  target_include_directories(configforge_query SYSTEM
                             PRIVATE ${PostgreSQL_INCLUDE_DIRS})
  target_link_libraries(configforge_query PRIVATE ${PostgreSQL_LIBRARIES})
  if(WIN32)
    target_link_libraries(configforge_query PRIVATE ws2_32)
  endif()
endif()
if(MINGW)
  target_link_libraries(configforge_query PRIVATE -municode) # args.c has wmain
endif()
set_target_properties(
  configforge_query
  PROPERTIES C_STANDARD 90
             C_STANDARD_REQUIRED ON
             C_EXTENSIONS OFF
             OUTPUT_NAME configforge-query
             RUNTIME_OUTPUT_DIRECTORY ${CF_TOOLS_DIR})
configforge_apply_warnings(configforge_query)
configforge_apply_hardening(configforge_query)
configforge_apply_analysis(configforge_query)

# Everything clang-tidy checks, less cert-err33-c, as Doctor's.
if(CMAKE_C_CLANG_TIDY)
  set(query_tidy ${CMAKE_C_CLANG_TIDY} --checks=-cert-err33-c)
  set_property(TARGET configforge_query PROPERTY C_CLANG_TIDY "${query_tidy}")
endif()

# In a Windows shared build the tests' programs stay in bin/ beside the
# DLL; a tool that links the library gets it copied beside it.
if(WIN32 AND BUILD_SHARED_LIBS)
  add_custom_command(
    TARGET configforge_query
    POST_BUILD
    COMMAND
      ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:ConfigForge::configforge_serialize>
      $<TARGET_FILE:ConfigForge::configforge> $<TARGET_FILE_DIR:configforge_query>
    VERBATIM)
endif()
# An installed shared build finds the library by its run path.
if(BUILD_SHARED_LIBS AND NOT WIN32)
  if(APPLE)
    set(query_rpath "@loader_path/../${CMAKE_INSTALL_LIBDIR}")
  else()
    set(query_rpath "$ORIGIN/../${CMAKE_INSTALL_LIBDIR}")
  endif()
  set_property(TARGET configforge_query PROPERTY INSTALL_RPATH "${query_rpath}")
endif()
