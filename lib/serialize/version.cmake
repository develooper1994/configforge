# Independent entry point. The root build still uses its existing targets.
get_filename_component(CF_REPO_ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." REALPATH)
get_filename_component(_cf_serialize_src "${CMAKE_CURRENT_SOURCE_DIR}" REALPATH)
get_filename_component(_cf_serialize_bin "${CMAKE_CURRENT_BINARY_DIR}" REALPATH)
if(_cf_serialize_src STREQUAL _cf_serialize_bin)
  message(FATAL_ERROR "Use cmake -S lib/serialize -B build-serialize")
endif()

set(_cf_serialize_version_header
    "${CMAKE_CURRENT_LIST_DIR}/include/configforge/cf_serialize_version.h")
set_property(
  DIRECTORY
  APPEND
  PROPERTY CMAKE_CONFIGURE_DEPENDS "${_cf_serialize_version_header}")
foreach(part MAJOR MINOR PATCH)
  file(STRINGS "${_cf_serialize_version_header}" _cf_version_line
       REGEX "^#define CF_SERIALIZE_VERSION_${part} [0-9]+$")
  if(NOT _cf_version_line MATCHES " ([0-9]+)$")
    message(FATAL_ERROR "Missing serialization version part: ${part}")
  endif()
  set(_cf_serialize_${part} "${CMAKE_MATCH_1}")
endforeach()
