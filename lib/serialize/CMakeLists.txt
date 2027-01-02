# The formats, codecs and document events. It may include the headers
# listed in cmake/ConfigForgeSerialize.cmake and no others, and calls only
# itself and the leaf files its dependencies declare (SERIALIZE_SOURCES);
# gate.layering checks it, so that this layer can be a library of its own.
#
# It is: configforge_serialize (D-90). Both libraries compile these files,
# so libconfigforge carries every function of the serialization library.
cmake_minimum_required(VERSION 3.10)
if(NOT CF_WHOLE_PROJECT AND NOT CF_COMPONENT_DEPENDENCY)
  include("${CMAKE_CURRENT_LIST_DIR}/version.cmake")
  project(
    ConfigForgeSerialize
    VERSION
      "${_cf_serialize_MAJOR}.${_cf_serialize_MINOR}.${_cf_serialize_PATCH}"
    LANGUAGES C)
  include("${CMAKE_CURRENT_LIST_DIR}/project.cmake")
elseif(NOT CF_WHOLE_PROJECT)
  include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/ConfigForgeCVersion.cmake")
endif()
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/ConfigForgeComponent.cmake")

include(${CMAKE_CURRENT_LIST_DIR}/backends.cmake)

set(cf_serialize_sources
    src/blob.c
    src/codec.c
    src/window.c
    src/detect.c
    src/tlv.c
    src/compose.c
    src/dom.c
    src/lazy.c
    src/lazy_pick.c
    src/doc_comments.c
    src/docedit.c
    src/docedit_api.c
    src/json_edit.c
    src/ini_edit.c
    src/toml_edit.c
    src/yaml_edit.c
    src/tlv_edit.c
    src/schema_codec.c
    src/properties_edit.c
    src/version.c)
foreach(
  f
  INI:ini
  JSON:json
  TOML:toml
  PROPERTIES:properties
  CSV:csv
  CBOR:cbor
  MSGPACK:msgpack
  BSON:bson
  UBJSON:ubjson
  SMILE:smile
  ION:ion
  BENCODE:bencode
  AVRO:avro
  PROTOBUF:protobuf
  THRIFT:thrift
  FLATBUFFERS:flatbuffers
  CAPNP:capnp
  PLIST:bplist
  PLIST:plist_xml
  XML:xml
  HCL:hcl
  HOCON:hocon
  KDL:kdl
  HTML:html)
  string(REPLACE ":" ";" parts "${f}")
  list(GET parts 0 option)
  list(GET parts 1 file)
  if(CF_WITH_${option})
    list(APPEND cf_serialize_sources src/${file}.c)
    # The writer, a file of its own (D-150).
    if(CF_WITH_EMIT AND EXISTS "${CMAKE_CURRENT_LIST_DIR}/src/${file}_emit.c")
      list(APPEND cf_serialize_sources src/${file}_emit.c)
    endif()
  endif()
endforeach()
# What the readers of the binary formats share.
if(CF_WITH_MSGPACK OR CF_WITH_BSON OR CF_WITH_UBJSON OR CF_WITH_SMILE OR CF_WITH_ION OR CF_WITH_BENCODE OR CF_WITH_AVRO OR CF_WITH_PROTOBUF OR CF_WITH_THRIFT OR CF_WITH_FLATBUFFERS OR CF_WITH_CAPNP OR CF_WITH_PLIST)
  list(APPEND cf_serialize_sources src/binscan.c)
endif()
# What the readers of the configuration languages share.
if(CF_WITH_PLIST
   OR CF_WITH_XML
   OR CF_WITH_HCL
   OR CF_WITH_HOCON
   OR CF_WITH_KDL)
  list(APPEND cf_serialize_sources src/treescan.c)
endif()
# The writer of HCL and HOCON, which is one.
if(CF_WITH_EMIT AND (CF_WITH_HCL OR CF_WITH_HOCON))
  list(APPEND cf_serialize_sources src/braces_emit.c)
endif()
if(CF_WITH_EMIT
   AND CF_WITH_DOM
   AND (CF_WITH_PROTOBUF
        OR CF_WITH_THRIFT
        OR CF_WITH_AVRO
        OR CF_WITH_FLATBUFFERS
        OR CF_WITH_CAPNP))
  list(APPEND cf_serialize_sources src/tree_emit.c)
endif()
list(APPEND cf_serialize_sources ${cf_serialize_files})
if(CF_SERIALIZE_PROJECT)
  cf_serialize_target()
endif()

cf_component(
  serialize
  DEPENDS
  port
  numeric
  base
  text
  platform:cf_platform_file.h
  platform:cf_file.h
  SOURCES
  ${cf_serialize_sources}
  SERIALIZE_SOURCES
  ${cf_serialize_sources})

foreach(t ${CF_TARGETS})
  if(cf_serialize_defs)
    target_compile_definitions(${t} PRIVATE ${cf_serialize_defs})
  endif()
  if(cf_serialize_sysinclude)
    target_include_directories(${t} SYSTEM PRIVATE ${cf_serialize_sysinclude})
  endif()
  if(cf_serialize_include)
    target_include_directories(${t} PRIVATE ${cf_serialize_include})
  endif()
endforeach()

# Alone, the target is made here, so its parser is linked and yaml.c
# compiled as C11 here, as the top-level CMakeLists.txt does for the two
# libraries (a source file's properties and a link belong to the directory
# of the target under the policies of CMake 3.10).
if(NOT CF_WHOLE_PROJECT)
  if(CF_WITH_YAML)
    if(CF_SERIALIZE_PROJECT AND (_CF_YAML_LIBYAML OR _CF_YAML_LIBFYAML))
      if(_CF_YAML_LIBFYAML)
        set(_cf_installed_yaml PkgConfig::ConfigForgeSerializeFYAML)
      else()
        set(_cf_installed_yaml ConfigForgeSerialize::LibYAML)
      endif()
      target_link_libraries(
        ${CF_FULL_TARGET} PRIVATE $<BUILD_INTERFACE:${CF_YAML_LIBRARY}>
                                  $<INSTALL_INTERFACE:${_cf_installed_yaml}>)
    else()
      target_link_libraries(${CF_FULL_TARGET} PRIVATE ${CF_YAML_LIBRARY})
    endif()
    if(_CF_YAML_LIBFYAML AND NOT MSVC)
      cf_source_needs_c(
        src/yaml.c 11 REASON
        "libfyaml's header needs C11 (0.9.x's pre-C11 fallback for \
atomics does not compile)")
    endif()
  endif()
endif()

if(CF_SERIALIZE_PROJECT)
  include("${CMAKE_CURRENT_LIST_DIR}/install.cmake")
  if(BUILD_TESTING
     AND CF_BUILD_TESTING
     AND CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    add_subdirectory(tests)
  endif()
endif()
