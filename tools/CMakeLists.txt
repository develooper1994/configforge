# Every tool is built into one directory, so that the front door finds
# the tools beside itself in the build tree as it does in an install
# (a multi-config generator adds its Debug/ or Release/ below it).
set(CF_TOOLS_DIR ${CMAKE_BINARY_DIR}/tools/bin)
include(GNUInstallDirs)

# `configforge <command>` runs `configforge-<command>`.
add_subdirectory(configforge)

option(CF_WITH_JQ "Build configforge-jq (requires libjq)" OFF)
if(CF_WITH_JQ)
  if(NOT CF_WITH_EMIT)
    message(FATAL_ERROR "CF_WITH_JQ requires CF_WITH_EMIT for document output")
  endif()
  if(NOT TARGET configforge_front OR NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    message(
      FATAL_ERROR "CF_WITH_JQ requires Linux process time and memory limits")
  endif()
  add_subdirectory(jq)
  target_compile_definitions(configforge_front PRIVATE CF_TOOL_WITH_JQ=1)
endif()

# The serialization library's program needs neither the JSON option nor
# the report: it reads whatever formats the build has.
add_subdirectory(codec)
add_subdirectory(diff)

# Doctor reads reports (JSON) and its adapters write them.
if(CF_WITH_JSON AND CF_WITH_REPORT)
  add_subdirectory(doctor)
else()
  message(STATUS "doctor needs CF_WITH_JSON and CF_WITH_REPORT; not built")
endif()

# The contract's program reads the contract with the JSON reader and
# writes it through cf_schema_write: built where Doctor is.
if(CF_WITH_SCHEMA AND CF_WITH_REPORT)
  add_subdirectory(gen)
else()
  message(STATUS "gen needs CF_WITH_SCHEMA and CF_WITH_REPORT; not built")
endif()

# One SQL statement over documents and SQLite tables (D-246). AUTO preserves
# the existing default, while ON can use SQLite just for this executable.
set(CF_BUILD_QUERY
    AUTO
    CACHE STRING "Build configforge-query (AUTO, ON or OFF)")
set_property(CACHE CF_BUILD_QUERY PROPERTY STRINGS AUTO ON OFF)
if(CF_BUILD_QUERY STREQUAL "ON" OR (CF_BUILD_QUERY STREQUAL "AUTO"
                                    AND CF_WITH_SQLITE))
  add_subdirectory(query)
elseif(NOT CF_BUILD_QUERY STREQUAL "OFF" AND NOT CF_BUILD_QUERY STREQUAL "AUTO")
  message(FATAL_ERROR "CF_BUILD_QUERY must be AUTO, ON or OFF")
endif()

# The programs, for `cmake --install`: the front door and every tool
# it runs, in one directory (D-99).
foreach(
  t
  configforge_front
  doctor
  configforge_gen
  configforge_codec
  configforge_diff
  configforge_jq
  configforge_query)
  if(TARGET ${t})
    install(TARGETS ${t} RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
                                 COMPONENT tools)
  endif()
endforeach()
