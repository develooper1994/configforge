# Exercise the same staged-executable check used by the release workflow.
# WORK is a dedicated CTest build directory, not a release prefix.
if(NOT IS_DIRECTORY "${TOOLS_DIR}" OR NOT IS_DIRECTORY "${WORK}")
  message(FATAL_ERROR "Expected tool and work directories")
endif()
set(stage "${WORK}/stage")
file(MAKE_DIRECTORY "${stage}/bin")
if(CMAKE_HOST_UNIX)
  set(from "-DSTRIP_FROM=${TOOLS_DIR}")
elseif(CMAKE_HOST_WIN32)
  foreach(
    tool
    configforge
    configforge-doctor
    configforge-gen
    configforge-codec
    configforge-diff)
    file(COPY "${TOOLS_DIR}/${tool}.exe" DESTINATION "${stage}/bin")
  endforeach()
else()
  message(FATAL_ERROR "Unsupported release smoke host")
endif()
execute_process(COMMAND "${CMAKE_COMMAND}" "-DSTAGE=${stage}" "-DWORK=${WORK}"
                        ${from} -P "${CHECK_SCRIPT}" RESULT_VARIABLE rc)
if(NOT rc STREQUAL "0")
  message(FATAL_ERROR "Release-stage smoke test failed: ${rc}")
endif()
