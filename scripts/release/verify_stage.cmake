# Verify the release tools after native stripping and before archiving.
# STRIP_FROM is optional and only supported for a native Unix Release build.
# This operates on the staged command-line tools, never the SDK artifacts.
# WITH_QUERY=ON: configforge-query ships too, and has to read and to write.
cmake_minimum_required(VERSION 3.16)
if(NOT DEFINED STAGE
   OR "${STAGE}" STREQUAL ""
   OR NOT DEFINED WORK
   OR NOT IS_DIRECTORY "${STAGE}/bin"
   OR NOT IS_DIRECTORY "${WORK}")
  message(
    FATAL_ERROR
      "Release verification needs an installed STAGE and a WORK directory")
endif()
set(tools
    configforge
    configforge-doctor
    configforge-gen
    configforge-codec
    configforge-diff)
if(WITH_QUERY)
  list(APPEND tools configforge-query)
endif()
if(DEFINED STRIP_FROM)
  if(NOT RELEASE_CONFIG STREQUAL "Release")
    message(FATAL_ERROR "Stripping is only permitted for staged Release tools")
  endif()
  if(NOT CMAKE_HOST_UNIX OR NOT IS_DIRECTORY "${STRIP_FROM}")
    message(
      FATAL_ERROR "STRIP_FROM requires the native Unix build tools directory")
  endif()
  get_filename_component(source_bin "${STRIP_FROM}" REALPATH)
  get_filename_component(stage_bin "${STAGE}/bin" REALPATH)
  if(source_bin STREQUAL stage_bin)
    message(FATAL_ERROR "Refusing to strip build-tree executables in place")
  endif()
  find_program(native_install install)
  if(NOT native_install)
    message(FATAL_ERROR "Native install is required to strip release tools")
  endif()
  foreach(tool IN LISTS tools)
    if(NOT EXISTS "${source_bin}/${tool}")
      message(FATAL_ERROR "Release build tool is missing: ${tool}")
    endif()
  endforeach()
  foreach(tool IN LISTS tools)
    execute_process(
      COMMAND "${native_install}" -s -m 755 "${source_bin}/${tool}"
              "${stage_bin}/${tool}" RESULT_VARIABLE rc)
    if(NOT rc STREQUAL "0")
      message(
        FATAL_ERROR "Could not stage stripped release tool ${tool}: ${rc}")
    endif()
  endforeach()
endif()

set(suffix "")
if(CMAKE_HOST_WIN32)
  set(suffix ".exe")
endif()
foreach(tool IN LISTS tools)
  if(NOT EXISTS "${STAGE}/bin/${tool}${suffix}")
    message(FATAL_ERROR "Release executable is missing: ${tool}${suffix}")
  endif()
endforeach()

set(front "${STAGE}/bin/configforge${suffix}")
function(check_tool pattern)
  execute_process(
    COMMAND "${front}" ${ARGN}
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err
    WORKING_DIRECTORY "${WORK}"
    TIMEOUT 30)
  if(NOT rc STREQUAL "0" OR NOT out MATCHES "${pattern}")
    message(
      FATAL_ERROR "Staged configforge ${ARGN} failed (${rc}): ${out}${err}")
  endif()
endfunction()

file(WRITE "${WORK}/release-smoke.json" "{\"release\":{\"ok\":true}}\n")
check_tool("^ConfigForge [0-9]+" --version)
check_tool("^ConfigForge Doctor" doctor --version)
check_tool("^ConfigForge gen" gen --version)
check_tool(
  ""
  codec
  check
  "${WORK}/release-smoke.json"
  --as
  json)
check_tool("" diff "${WORK}/release-smoke.json" "${WORK}/release-smoke.json")
if(WITH_QUERY)
  # Read a document through SQLite, change it, and read what was written.
  set(rows "${WORK}/release-smoke-rows.json")
  file(WRITE "${rows}" "{\"s\":[{\"name\":\"web\",\"port\":80}]}\n")
  check_tool("^ConfigForge query" query --version)
  check_tool("web" query "SELECT name FROM t WHERE port = 80" --source
             "t=${rows}#s")
  check_tool("" query "UPDATE t SET port = 8080 WHERE name = 'web'" --source
             "t=${rows}#s" --write)
  check_tool("web" query "SELECT name FROM t WHERE port = 8080" --source
             "t=${rows}#s")
endif()
list(LENGTH tools count)
message(STATUS "Verified all ${count} staged ConfigForge tools")
