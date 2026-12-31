# Exercise the same staged-executable check used by the release workflow.
# WORK is a dedicated CTest build directory, not a release prefix.
if(NOT IS_DIRECTORY "${TOOLS_DIR}" OR NOT IS_DIRECTORY "${WORK}")
  message(FATAL_ERROR "Expected tool and work directories")
endif()
set(stage "${WORK}/stage")
file(MAKE_DIRECTORY "${stage}/bin")
set(from "")
if(CMAKE_HOST_UNIX AND RELEASE_CONFIG STREQUAL "Release")
  set(from "-DSTRIP_FROM=${TOOLS_DIR}")
elseif(CMAKE_HOST_UNIX OR CMAKE_HOST_WIN32)
  set(suffix "")
  if(CMAKE_HOST_WIN32)
    set(suffix ".exe")
  endif()
  set(tools configforge configforge-doctor configforge-gen configforge-codec
            configforge-diff)
  if(WITH_QUERY)
    list(APPEND tools configforge-query)
  endif()
  foreach(tool IN LISTS tools)
    file(COPY "${TOOLS_DIR}/${tool}${suffix}" DESTINATION "${stage}/bin")
  endforeach()
else()
  message(FATAL_ERROR "Unsupported release smoke host")
endif()
execute_process(
  COMMAND "${CMAKE_COMMAND}" "-DSTAGE=${stage}" "-DWORK=${WORK}"
          "-DRELEASE_CONFIG=${RELEASE_CONFIG}" "-DWITH_QUERY=${WITH_QUERY}"
          ${from} -P "${CHECK_SCRIPT}"
  RESULT_VARIABLE rc)
if(NOT rc STREQUAL "0")
  message(FATAL_ERROR "Release-stage smoke test failed: ${rc}")
endif()
