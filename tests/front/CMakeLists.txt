# The front door, `configforge <command>`: its own command line, and the
# programs it runs - Doctor, and one written here that only the PATH
# finds. front.cmake holds the cases.
set(have_doctor OFF)
set(have_gen OFF)
set(have_codec OFF)
set(front_cwd ${CMAKE_CURRENT_BINARY_DIR})
if(TARGET configforge_codec)
  set(have_codec ON)
endif()
if(TARGET doctor)
  set(have_doctor ON)
  # Where Doctor's fixtures are written.
  set(front_cwd ${CMAKE_BINARY_DIR}/tests/doctor)
endif()
if(TARGET configforge_gen)
  set(have_gen ON)
endif()
add_test(
  NAME front.run
  COMMAND
    ${CMAKE_COMMAND} -DFRONT=$<TARGET_FILE:configforge_front>
    -DHAVE_DOCTOR=${have_doctor} -DHAVE_GEN=${have_gen}
    -DHAVE_CODEC=${have_codec} -DHAVE_JSON=${CF_WITH_JSON}
    -DUNIX_HOST=${CMAKE_HOST_UNIX} -DWORK=${CMAKE_CURRENT_BINARY_DIR}/work -P
    ${CMAKE_CURRENT_SOURCE_DIR}/front.cmake
  WORKING_DIRECTORY ${front_cwd})
if(have_doctor)
  set_tests_properties(front.run PROPERTIES FIXTURES_REQUIRED DOCTOR_REPORTS)
endif()

# Its aliases convert a document, for which the build has to write one.
set(have_convert OFF)
if(have_codec AND CF_WITH_EMIT)
  set(have_convert ON)
endif()
add_test(
  NAME front.alias
  COMMAND
    ${CMAKE_COMMAND} -DFRONT=$<TARGET_FILE:configforge_front>
    -DHAVE_CODEC=${have_convert} -DWORK=${CMAKE_CURRENT_BINARY_DIR}/alias -P
    ${CMAKE_CURRENT_SOURCE_DIR}/alias.cmake)

if(TARGET configforge_front AND CF_WITH_JSON)
  find_package(Git QUIET)
  if(Git_FOUND AND TARGET configforge_diff)
    add_test(
      NAME front.git_difftool
      COMMAND
        ${CMAKE_COMMAND} "-DGIT_EXECUTABLE=${GIT_EXECUTABLE}"
        "-DFRONT_DIR=$<TARGET_FILE_DIR:configforge_front>"
        "-DTOOLS_PAGE=${PROJECT_SOURCE_DIR}/docs/Tools.md"
        "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/git_difftool" -P
        ${CMAKE_CURRENT_SOURCE_DIR}/git_difftool.cmake)
  endif()
  if(Git_FOUND)
    if(TARGET configforge_codec)
      add_test(
        NAME front.git_textconv
        COMMAND
          ${CMAKE_COMMAND} "-DGIT_EXECUTABLE=${GIT_EXECUTABLE}"
          "-DFRONT_DIR=$<TARGET_FILE_DIR:configforge_front>"
          "-DTOOLS_PAGE=${PROJECT_SOURCE_DIR}/docs/Tools.md"
          "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/git_textconv"
          "-DHAVE_YAML=${CF_WITH_YAML}" -P
          ${CMAKE_CURRENT_SOURCE_DIR}/git_textconv.cmake)
    endif()
  endif()
  # Half of its cases are --schema's, and one nests twenty mappings.
  if(TARGET configforge_diff
     AND CF_WITH_SCHEMA
     AND CF_MAX_DEPTH GREATER 20)
    add_test(
      NAME front.diff
      COMMAND
        ${CMAKE_COMMAND} -DFRONT=$<TARGET_FILE:configforge_front>
        -DHAVE_YAML=${CF_WITH_YAML} -DHAVE_CBOR=${CF_WITH_CBOR}
        -DWORK=${CMAKE_CURRENT_BINARY_DIR}/diff -P
        ${CMAKE_CURRENT_SOURCE_DIR}/diff.cmake)
  endif()
endif()

# Release validation on native static builds: run the copies that will ship,
# after strip on Unix. Cross builds and shared SDK tests keep their own lanes.
if(NOT CMAKE_CROSSCOMPILING
   AND NOT BUILD_SHARED_LIBS
   AND (CMAKE_HOST_UNIX OR CMAKE_HOST_WIN32)
   AND TARGET doctor
   AND TARGET configforge_gen
   AND TARGET configforge_codec
   AND TARGET configforge_diff)
  file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/release-stage")
  add_test(
    NAME front.release_stage
    COMMAND
      ${CMAKE_COMMAND} "-DTOOLS_DIR=$<TARGET_FILE_DIR:configforge_front>"
      "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/release-stage"
      "-DRELEASE_CONFIG=$<CONFIG>"
      "-DWITH_QUERY=$<TARGET_EXISTS:configforge_query>"
      "-DCHECK_SCRIPT=${CF_REPO_ROOT}/scripts/release/verify_stage.cmake" -P
      ${CMAKE_CURRENT_SOURCE_DIR}/release_stage.cmake)
endif()
