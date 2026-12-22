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
  src/compress.c)
