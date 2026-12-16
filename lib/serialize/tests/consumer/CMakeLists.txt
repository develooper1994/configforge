cmake_minimum_required(VERSION 3.10)
project(ConfigForgeSerializeConsumer LANGUAGES C)
enable_testing()

if(CF_SERIALIZE_TEST_FOREIGN_PROVIDER)
  add_library(other_serializer INTERFACE)
  add_library(ConfigForge::configforge_serialize ALIAS other_serializer)
endif()
if(DEFINED CF_SERIALIZE_SOURCE_DIR)
  add_subdirectory("${CF_SERIALIZE_SOURCE_DIR}" serialize-sdk)
else()
  find_package(ConfigForgeSerialize 2 CONFIG REQUIRED)
  find_package(ConfigForgeSerialize 2 CONFIG REQUIRED)
endif()
foreach(
  private_target
  ConfigForge::configforge
  cf_serialize
  cf_port
  cf_base
  cf_numeric
  cf_text
  cf_platform
  cf_lanes
  test_holds)
  if(TARGET ${private_target})
    message(FATAL_ERROR "The SDK exposed an internal target: ${private_target}")
  endif()
endforeach()
get_target_property(cf_defs ConfigForge::configforge_serialize
                    INTERFACE_COMPILE_DEFINITIONS)
foreach(def IN LISTS cf_defs)
  if(NOT def STREQUAL "CF_PLATFORM_NONE=1" AND NOT def STREQUAL
                                               "cf_defs-NOTFOUND")
    message(
      FATAL_ERROR "The SDK exported an internal compile definition: ${def}")
  endif()
endforeach()
get_target_property(cf_includes ConfigForge::configforge_serialize
                    INTERFACE_INCLUDE_DIRECTORIES)
if(cf_includes MATCHES "/lanes/include")
  message(FATAL_ERROR "The SDK exported the private Lanes headers")
endif()

# This existing client uses only the public serialization API. Compile it
# against the installed headers or the embedded target, not the root build.
add_executable(serialize_consumer ../test_serialize_alone.c)
set_target_properties(
  serialize_consumer
  PROPERTIES C_STANDARD 90
             C_STANDARD_REQUIRED ON
             C_EXTENSIONS OFF)
if(MSVC)
  target_compile_definitions(serialize_consumer PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
target_link_libraries(serialize_consumer
                      PRIVATE ConfigForge::configforge_serialize)
get_target_property(sdk_type ConfigForge::configforge_serialize TYPE)
if(WIN32 AND sdk_type STREQUAL "SHARED_LIBRARY")
  add_custom_command(
    TARGET serialize_consumer
    POST_BUILD
    COMMAND
      ${CMAKE_COMMAND} -E copy_if_different
      $<TARGET_FILE:ConfigForge::configforge_serialize>
      $<TARGET_FILE_DIR:serialize_consumer>)
endif()
add_test(NAME serialize_consumer COMMAND serialize_consumer)
