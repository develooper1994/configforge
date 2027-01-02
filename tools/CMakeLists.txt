# The programs, over the library's public interface and nothing else (D-345). A part
# of this build, or a build of their own against an installed library:
#
#     cmake -S tools -B build-tools -DCMAKE_PREFIX_PATH=<where it is installed>
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  cmake_minimum_required(VERSION 3.10)
  project(configforge_tools C)
  include(${CMAKE_CURRENT_LIST_DIR}/apart.cmake)
endif()

# Every tool is built into one directory, so that the front door finds
# the tools beside itself in the build tree as it does in an install
# (a multi-config generator adds its Debug/ or Release/ below it).
set(CF_TOOLS_DIR ${CF_BUILD_ROOT}/tools/bin)
include(GNUInstallDirs)

# CF_TOOLS (D-344), a list as CF_FORMATS is: given, a program that it does not
# name is not built, and one that it names is built or the configuring stops.
# `all` is every program but jq, which needs a library that few systems have.
option(CF_WITH_JQ "Build configforge-jq (requires libjq)" OFF)
set(CF_BUILD_QUERY
    AUTO
    CACHE STRING "Build configforge-query (AUTO, ON or OFF)")
set_property(CACHE CF_BUILD_QUERY PROPERTY STRINGS AUTO ON OFF)
if(NOT CF_BUILD_QUERY MATCHES "^(AUTO|ON|OFF)$")
  message(FATAL_ERROR "CF_BUILD_QUERY must be AUTO, ON or OFF")
endif()
string(REPLACE "," ";" tools_asked "${CF_TOOLS}")
string(TOLOWER "${tools_asked}" tools_asked)
foreach(tool ${tools_asked})
  if(NOT tool MATCHES "^(codec|diff|doctor|gen|query|jq|all|none)$")
    message(
      FATAL_ERROR "CF_TOOLS: '${tool}' is no program. They are: codec diff "
                  "doctor gen query jq; and all, none")
  endif()
endforeach()
list(LENGTH tools_asked tools_count)
if("none" IN_LIST tools_asked)
  if(tools_count GREATER 1)
    message(FATAL_ERROR "CF_TOOLS: 'none' stands alone, not in \"${CF_TOOLS}\"")
  endif()
  message(STATUS "tools: none")
  return()
endif()
if("all" IN_LIST tools_asked)
  list(
    APPEND
    tools_asked
    codec
    diff
    doctor
    gen
    query)
endif()
foreach(tool codec diff doctor gen)
  set(tool_${tool} ON)
  if(tools_asked AND NOT tool IN_LIST tools_asked)
    set(tool_${tool} OFF)
  endif()
endforeach()
if(tools_asked)
  foreach(pair "query;CF_BUILD_QUERY" "jq;CF_WITH_JQ")
    list(GET pair 0 tool)
    list(GET pair 1 option)
    if(tool IN_LIST tools_asked)
      set(${option} ON)
    else()
      set(${option} OFF)
    endif()
  endforeach()
endif()

# `configforge <command>` runs `configforge-<command>`.
add_subdirectory(configforge)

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
foreach(tool codec diff)
  if(tool_${tool})
    add_subdirectory(${tool})
  endif()
endforeach()

# Both are written over Doctor's rules, a library of the SDK (doctor/, D-345),
# which is there where CF_WITH_JSON, CF_WITH_REPORT and CF_BUILD_DOCTOR are; gen
# reads and writes the contract besides.
set(doctor_needs "CF_WITH_JSON and CF_WITH_REPORT")
set(gen_needs "CF_WITH_SCHEMA and CF_WITH_REPORT")
foreach(tool doctor gen)
  if(NOT TARGET ConfigForge::configforge_doctor OR (tool STREQUAL "gen" AND NOT
                                                              CF_WITH_SCHEMA))
    if(tool IN_LIST tools_asked)
      message(FATAL_ERROR "CF_TOOLS: ${tool} needs ${${tool}_needs}, and "
                          "CF_BUILD_DOCTOR not OFF")
    elseif(tool_${tool})
      message(STATUS "${tool} needs ${${tool}_needs}; not built")
    endif()
  elseif(tool_${tool})
    add_subdirectory(${tool})
  endif()
endforeach()

# One SQL statement over documents and SQLite tables (D-246). AUTO preserves
# the existing default, while ON can use SQLite just for this executable.
if(CF_BUILD_QUERY STREQUAL "ON" OR (CF_BUILD_QUERY STREQUAL "AUTO"
                                    AND CF_WITH_SQLITE))
  add_subdirectory(query)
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

set(tools_built "")
foreach(
  t
  codec
  diff
  doctor
  gen
  query
  jq)
  if(TARGET configforge_${t}
     AND NOT t STREQUAL "doctor"
     OR (t STREQUAL "doctor" AND TARGET doctor))
    string(APPEND tools_built " ${t}")
  endif()
endforeach()
message(STATUS "tools:${tools_built}")
