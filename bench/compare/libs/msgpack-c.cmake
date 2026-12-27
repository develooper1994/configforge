# msgpack-c: the C library's sources, as its Files.cmake lists them. Its two generated
# headers are made from the .in files it ships.
include(TestBigEndian)
test_big_endian(cfb_big)
if(cfb_big)
  set(MSGPACK_ENDIAN_BIG_BYTE 1)
  set(MSGPACK_ENDIAN_LITTLE_BYTE 0)
else()
  set(MSGPACK_ENDIAN_BIG_BYTE 0)
  set(MSGPACK_ENDIAN_LITTLE_BYTE 1)
endif()
set(msgpack_gen "${CMAKE_BINARY_DIR}/gen/msgpack-c")
foreach(name sysdep pack_template)
  configure_file("${LIB_DIR}/cmake/${name}.h.in"
                 "${msgpack_gen}/msgpack/${name}.h" @ONLY)
endforeach()
cfb_library(
  msgpack-c
  SOURCES
  "${LIB_DIR}/src/objectc.c"
  "${LIB_DIR}/src/unpack.c"
  "${LIB_DIR}/src/version.c"
  "${LIB_DIR}/src/vrefbuffer.c"
  "${LIB_DIR}/src/zone.c"
  INCLUDES
  "${LIB_DIR}/include"
  "${msgpack_gen}"
  "${msgpack_gen}/msgpack")
cfb_adapter(
  msgpack-c
  adapters/msgpack-c.cpp
  VERSIONOF
  msgpack-c
  LIBS
  msgpack-c)
