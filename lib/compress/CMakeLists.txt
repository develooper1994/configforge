# Compression's interfaces and their bounds (D-196, D-197, D-221): bytes in,
# bytes out, knowing nothing of serialization, codecs or configuration. The
# methods (gzip, zstd) are options of their own; this is what they fill.
cmake_minimum_required(VERSION 3.10)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  project(cf_compress C)
  # The source is empty without its option, which is off by default. The name
  # is composed so that gate.profiles does not take this for the declaration.
  foreach(part COMPRESS)
    set(CF_WITH_${part} ON CACHE BOOL "the compression interfaces")
  endforeach()
  include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/ConfigForgeOptions.cmake)
endif()
include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/ConfigForgeComponent.cmake)

cf_component(
  compress
  DEPENDS
  port
  numeric
  base
  SOURCES
  src/compress.c
  src/stream.c
  src/gzip.c
  src/zstd.c)

# gzip through zlib (D-198), found as a header and a library like the other
# dependencies. Without it the method still exists and refuses by name.
if(CF_WITH_ZLIB)
  find_path(CF_ZLIB_INCLUDE_DIR zlib.h)
  find_library(CF_ZLIB_LIBRARY NAMES z zlib zlibstatic zs)
  if(NOT CF_ZLIB_INCLUDE_DIR OR NOT CF_ZLIB_LIBRARY)
    message(
      FATAL_ERROR
        "CF_WITH_ZLIB needs zlib: install it (zlib1g-dev, brew install "
        "zlib, vcpkg install zlib) or point CMAKE_PREFIX_PATH at it")
  endif()
  # The first line that says it: zlib's own is '#define ZLIB_VERSION "1.3.1"'.
  file(STRINGS "${CF_ZLIB_INCLUDE_DIR}/zlib.h" zlib_version
       REGEX "^#[ \t]*define[ \t]+ZLIB_VERSION[ \t]+\"")
  string(REGEX MATCH "[0-9]+(\\.[0-9]+)+" zlib_version "${zlib_version}")
  if(zlib_version VERSION_LESS 1.2.13)
    message(FATAL_ERROR "CF_WITH_ZLIB needs zlib 1.2.13 or later (CVE-2022-"
                        "37434); ${CF_ZLIB_INCLUDE_DIR} has ${zlib_version}")
  endif()
  foreach(t ${CF_TARGETS})
    target_include_directories(${t} PRIVATE ${CF_ZLIB_INCLUDE_DIR})
  endforeach()
  # Linked where the target is made: here alone, the top-level
  # CMakeLists.txt in the whole project.
  if(NOT CF_WHOLE_PROJECT)
    target_link_libraries(cf_compress PRIVATE ${CF_ZLIB_LIBRARY})
  endif()
endif()

# zstd through libzstd (D-199), in the same way.
if(CF_WITH_ZSTD)
  find_path(CF_ZSTD_INCLUDE_DIR zstd.h)
  find_library(CF_ZSTD_LIBRARY NAMES zstd libzstd zstd_static libzstd_static)
  if(NOT CF_ZSTD_INCLUDE_DIR OR NOT CF_ZSTD_LIBRARY)
    message(
      FATAL_ERROR
        "CF_WITH_ZSTD needs zstd: install it (libzstd-dev, brew install "
        "zstd, vcpkg install zstd) or point CMAKE_PREFIX_PATH at it")
  endif()
  set(zstd_version "")
  foreach(part MAJOR MINOR RELEASE)
    file(STRINGS "${CF_ZSTD_INCLUDE_DIR}/zstd.h" line
         REGEX "^#[ \t]*define[ \t]+ZSTD_VERSION_${part}[ \t]+[0-9]+")
    string(REGEX MATCH "[0-9]+" line "${line}")
    list(APPEND zstd_version "${line}")
  endforeach()
  string(REPLACE ";" "." zstd_version "${zstd_version}")
  if(zstd_version VERSION_LESS 1.5.0)
    message(FATAL_ERROR "CF_WITH_ZSTD needs zstd 1.5.0 or later; "
                        "${CF_ZSTD_INCLUDE_DIR} has ${zstd_version}")
  endif()
  foreach(t ${CF_TARGETS})
    target_include_directories(${t} PRIVATE ${CF_ZSTD_INCLUDE_DIR})
  endforeach()
  if(NOT CF_WHOLE_PROJECT)
    target_link_libraries(cf_compress PRIVATE ${CF_ZSTD_LIBRARY})
  endif()
endif()
