# libxml2: the parser with no optional part (no iconv, ICU, zlib, lzma, HTTP,
# threads, modules, programs, tests or catalog), as tests/fuzz builds it.
# Its own CMakeLists.txt is added only to make the headers it generates and to
# say which sources and definitions that configuration has; those are then
# compiled here with the comparison's flags and nothing else.
function(cfb_libxml2_headers)
  set(BUILD_SHARED_LIBS OFF)
  foreach(opt ICONV ICU ZLIB LZMA HTTP THREADS MODULES PYTHON PROGRAMS TESTS
              DOCS CATALOG READLINE)
    set(LIBXML2_WITH_${opt} OFF)
  endforeach()
  set(LIBXML2_INSTALL OFF)
  add_subdirectory("${LIB_DIR}" "${CMAKE_BINARY_DIR}/libxml2" EXCLUDE_FROM_ALL)
endfunction()
cfb_libxml2_headers()
get_target_property(xml_sources LibXml2 SOURCES)
get_target_property(xml_defines LibXml2 COMPILE_DEFINITIONS)
if(NOT xml_defines)
  set(xml_defines "")
endif()
set(xml_files "")
foreach(s ${xml_sources})
  if(s MATCHES "\\.c$")
    get_filename_component(path "${s}" ABSOLUTE BASE_DIR "${LIB_DIR}")
    list(APPEND xml_files "${path}")
  endif()
endforeach()
cfb_library(
  libxml2
  SOURCES
  ${xml_files}
  INCLUDES
  "${LIB_DIR}/include"
  "${CMAKE_BINARY_DIR}/libxml2"
  DEFINITIONS
  LIBXML_STATIC
  ${xml_defines})
foreach(kind lib sizelib)
  target_include_directories(${kind}_libxml2 PRIVATE "${LIB_DIR}")
  target_link_libraries(${kind}_libxml2 PUBLIC m)
endforeach()
cfb_adapter(
  libxml2
  adapters/libxml2.cpp
  VERSIONOF
  libxml2
  LIBS
  libxml2)
