add_test(NAME matrix.sizes COMMAND ${CMAKE_COMMAND} "-DSRC=${CMAKE_SOURCE_DIR}"
                                   -P "${CMAKE_CURRENT_SOURCE_DIR}/sizes.cmake")

add_test(NAME matrix.script
         COMMAND ${CMAKE_COMMAND} "-DSRC=${CMAKE_SOURCE_DIR}" -DMATRIX_LIB=ON
                 -P "${CMAKE_CURRENT_SOURCE_DIR}/matrix.cmake")

add_test(NAME matrix.markers
         COMMAND ${CMAKE_COMMAND} "-DSRC=${CMAKE_SOURCE_DIR}" -DMATRIX_LIB=ON
                 -DMARKERS=ON -P "${CMAKE_CURRENT_SOURCE_DIR}/matrix.cmake")

add_test(NAME matrix.tables
         COMMAND ${CMAKE_COMMAND} "-DSRC=${CMAKE_SOURCE_DIR}" -DMATRIX_LIB=ON
                 -P "${CMAKE_CURRENT_SOURCE_DIR}/tables.cmake")

add_test(
  NAME sizes.arm-args
  COMMAND
    ${CMAKE_COMMAND} "-DSRC=${CMAKE_SOURCE_DIR}"
    "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/sizes-arm" -P
    "${CMAKE_CURRENT_SOURCE_DIR}/sizes-arm.cmake")

# The writers are files of their own, linked only with cf_emit (D-150).
add_test(
  NAME matrix.emit_apart
  COMMAND
    ${CMAKE_COMMAND} "-DSRC=${CMAKE_SOURCE_DIR}"
    "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/emit-apart" -P
    "${CMAKE_CURRENT_SOURCE_DIR}/emit_apart.cmake")

# A family switched off takes each of its formats with it (D-150).
add_test(
  NAME matrix.families
  COMMAND
    ${CMAKE_COMMAND} "-DSRC=${CMAKE_SOURCE_DIR}"
    "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/families" -P
    "${CMAKE_CURRENT_SOURCE_DIR}/families.cmake")

# And each source by itself (D-343).
foreach(source ENV CLI SECRETS REGISTRY SEARCH)
  string(TOLOWER ${source} name)
  add_test(NAME matrix.without_${name}
           COMMAND ${CMAKE_COMMAND} "-DSRC=${CMAKE_SOURCE_DIR}"
                   "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/sources"
                   -DSOURCE=${source} -P
                   "${CMAKE_CURRENT_SOURCE_DIR}/sources.cmake")
endforeach()

# And the list of them.
add_test(NAME matrix.sources_list
         COMMAND ${CMAKE_COMMAND} "-DSRC=${CMAKE_SOURCE_DIR}"
                 "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/sources-list" -P
                 "${CMAKE_CURRENT_SOURCE_DIR}/sources_list.cmake")

# And each program (D-344).
add_test(
  NAME matrix.tools
  COMMAND
    ${CMAKE_COMMAND} "-DSRC=${CMAKE_SOURCE_DIR}"
    "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/tools" -P
    "${CMAKE_CURRENT_SOURCE_DIR}/tools.cmake")
add_test(
  NAME matrix.taken_in
  COMMAND
    ${CMAKE_COMMAND} "-DSRC=${CMAKE_SOURCE_DIR}"
    "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/taken-in" -DPARENT=ON -P
    "${CMAKE_CURRENT_SOURCE_DIR}/tools.cmake")

# And all of them against an installed library, with no lib/ beside them (D-345):
# once static, once shared with a compression. Not with MSVC: a DLL
# would have to be beside each program first.
if(NOT CMAKE_CROSSCOMPILING AND NOT MSVC)
  add_test(
    NAME matrix.tools_apart
    COMMAND
      ${CMAKE_COMMAND} "-DSRC=${CMAKE_SOURCE_DIR}"
      "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/apart" -P
      "${CMAKE_CURRENT_SOURCE_DIR}/apart.cmake")
  add_test(
    NAME matrix.tools_apart_shared
    COMMAND
      ${CMAKE_COMMAND} "-DSRC=${CMAKE_SOURCE_DIR}"
      "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/apart-shared"
      "-DOPTIONS=-DBUILD_SHARED_LIBS=ON;-DCF_WITH_COMPRESS=ON;-DCF_WITH_INFLATE=ON"
      -P "${CMAKE_CURRENT_SOURCE_DIR}/apart.cmake")
endif()
