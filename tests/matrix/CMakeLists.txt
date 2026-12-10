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

# It lists a static library's members with GNU ar: a .a from the default
# generator. On Windows the inner configure picks Visual Studio, whose .lib
# sits under a configuration directory; the same split is checked on Linux
# and macOS.
if(NOT WIN32)
  add_test(NAME matrix.emit_apart
           COMMAND ${CMAKE_COMMAND} "-DSRC=${CMAKE_SOURCE_DIR}"
                   "-DWORK=${CMAKE_BINARY_DIR}/emit-apart" -P
                   "${CMAKE_CURRENT_SOURCE_DIR}/emit_apart.cmake")
endif()
