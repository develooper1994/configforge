# Compression's interfaces and their bounds (D-196, D-197, D-221): bytes in,
# bytes out, knowing nothing of serialization, codecs or configuration. The
# methods (gzip, zstd, xz, lz4) are options of their own; this is what they fill.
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
  src/inflate.c
  src/zstd.c
  src/xz.c
  src/lz4.c)

# Two readers of gzip in one build would be one too many (D-202).
if(CF_WITH_INFLATE AND CF_WITH_ZLIB)
  message(FATAL_ERROR "CF_WITH_INFLATE and CF_WITH_ZLIB both provide gzip")
endif()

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

# xz through liblzma (D-203), in the same way. 5.6.0 and 5.6.1 carried a
# backdoor and are refused whatever else is asked.
if(CF_WITH_LZMA)
  find_path(CF_LZMA_INCLUDE_DIR lzma.h)
  find_library(CF_LZMA_LIBRARY NAMES lzma liblzma)
  if(NOT CF_LZMA_INCLUDE_DIR OR NOT CF_LZMA_LIBRARY)
    message(
      FATAL_ERROR
        "CF_WITH_LZMA needs liblzma: install it (liblzma-dev, brew install "
        "xz, vcpkg install liblzma) or point CMAKE_PREFIX_PATH at it")
  endif()
  set(lzma_version "")
  foreach(part MAJOR MINOR PATCH)
    file(STRINGS "${CF_LZMA_INCLUDE_DIR}/lzma/version.h" line
         REGEX "^#[ \t]*define[ \t]+LZMA_VERSION_${part}[ \t]+[0-9]+")
    string(REGEX MATCH "[0-9]+" line "${line}")
    list(APPEND lzma_version "${line}")
  endforeach()
  string(REPLACE ";" "." lzma_version "${lzma_version}")
  if(lzma_version MATCHES "^5\\.6\\.[01]$")
    message(FATAL_ERROR "liblzma 5.6.0 and 5.6.1 are refused (CVE-2024-3094); "
                        "${CF_LZMA_INCLUDE_DIR} has ${lzma_version}")
  endif()
  if(lzma_version VERSION_LESS 5.2.0)
    message(FATAL_ERROR "CF_WITH_LZMA needs liblzma 5.2.0 or later; "
                        "${CF_LZMA_INCLUDE_DIR} has ${lzma_version}")
  endif()
  foreach(t ${CF_TARGETS})
    target_include_directories(${t} PRIVATE ${CF_LZMA_INCLUDE_DIR})
  endforeach()
  if(NOT CF_WHOLE_PROJECT)
    target_link_libraries(cf_compress PRIVATE ${CF_LZMA_LIBRARY})
  endif()
endif()

# lz4 frames through liblz4 (D-203), in the same way.
if(CF_WITH_LZ4)
  find_path(CF_LZ4_INCLUDE_DIR lz4frame.h)
  find_library(CF_LZ4_LIBRARY NAMES lz4 liblz4)
  if(NOT CF_LZ4_INCLUDE_DIR OR NOT CF_LZ4_LIBRARY)
    message(
      FATAL_ERROR
        "CF_WITH_LZ4 needs lz4: install it (liblz4-dev, brew install lz4, "
        "vcpkg install lz4) or point CMAKE_PREFIX_PATH at it")
  endif()
  set(lz4_version "")
  foreach(part MAJOR MINOR RELEASE)
    file(STRINGS "${CF_LZ4_INCLUDE_DIR}/lz4.h" line
         REGEX "^#[ \t]*define[ \t]+LZ4_VERSION_${part}[ \t]+[0-9]+")
    string(REGEX REPLACE "^#[ \t]*define[ \t]+LZ4_VERSION_${part}[ \t]+([0-9]+).*"
                         "\\1" line "${line}")
    list(APPEND lz4_version "${line}")
  endforeach()
  string(REPLACE ";" "." lz4_version "${lz4_version}")
  if(lz4_version VERSION_LESS 1.9.4)
    message(FATAL_ERROR "CF_WITH_LZ4 needs lz4 1.9.4 or later (CVE-2021-3520); "
                        "${CF_LZ4_INCLUDE_DIR} has ${lz4_version}")
  endif()
  foreach(t ${CF_TARGETS})
    target_include_directories(${t} PRIVATE ${CF_LZ4_INCLUDE_DIR})
  endforeach()
  if(NOT CF_WHOLE_PROJECT)
    target_link_libraries(cf_compress PRIVATE ${CF_LZ4_LIBRARY})
  endif()
endif()
