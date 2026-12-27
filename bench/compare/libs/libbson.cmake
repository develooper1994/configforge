# libbson, out of the MongoDB C driver: its own sources and those of the driver's
# `common` that it calls. Its three generated headers are made from the .in files it
# ships, with what its CMakeLists.txt finds on Linux.
include(TestBigEndian)
test_big_endian(cfb_big)
set(BSON_BYTE_ORDER 1234)
if(cfb_big)
  set(BSON_BYTE_ORDER 4321)
endif()
set(BSON_OS 1)
foreach(name STDBOOL_H CLOCK_GETTIME STRINGS_H STRNLEN SNPRINTF GMTIME_R TIMESPEC
             RAND_R ALIGNED_ALLOC)
  set(BSON_HAVE_${name} 1)
endforeach()
set(BSON_HAVE_STRLCPY 0)
set(MONGOC_ENABLE_DEBUG_ASSERTIONS 0)
set(libbson_VERSION_MAJOR 2)
set(libbson_VERSION_MINOR 6)
set(libbson_VERSION_PATCH 1)
set(libbson_VERSION_PRERELEASE "")
set(libbson_VERSION_FULL 2.6.1)
set(bson_gen "${CMAKE_BINARY_DIR}/gen/libbson")
set(bson_src "${LIB_DIR}/src/libbson/src")
set(bson_common "${LIB_DIR}/src/common/src")
configure_file("${bson_src}/bson/config.h.in" "${bson_gen}/bson/config.h" @ONLY)
configure_file("${bson_src}/bson/version.h.in" "${bson_gen}/bson/version.h" @ONLY)
configure_file("${bson_common}/common-config.h.in" "${bson_gen}/common-config.h" @ONLY)
file(GLOB bson_files "${bson_src}/bson/*.c")
cfb_library(
  libbson
  SOURCES
  ${bson_files}
  "${bson_src}/jsonsl/jsonsl.c"
  "${bson_common}/common-atomic.c"
  "${bson_common}/common-b64.c"
  "${bson_common}/common-json.c"
  "${bson_common}/common-oid.c"
  "${bson_common}/common-string.c"
  "${bson_common}/common-thread.c"
  INCLUDES
  "${bson_src}"
  "${bson_common}"
  "${bson_gen}"
  DEFINITIONS
  BSON_STATIC
  BSON_COMPILATION
  _GNU_SOURCE)
cfb_adapter(
  libbson
  adapters/libbson.cpp
  VERSIONOF
  libbson
  LIBS
  libbson)
