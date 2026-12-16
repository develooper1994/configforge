cmake_minimum_required(VERSION 3.12)
project(ConfigForgeFormatModes LANGUAGES C)
enable_testing()
add_subdirectory(../../lib/serialize serialize EXCLUDE_FROM_ALL)
add_executable(cf_format_modes modes.c)
set_target_properties(
  cf_format_modes
  PROPERTIES C_STANDARD 90
             C_STANDARD_REQUIRED ON
             C_EXTENSIONS OFF)
target_link_libraries(cf_format_modes PRIVATE ConfigForge::configforge_serialize)
option(CF_FORMAT_CBOR_PROJECTION_PILOT "Build the private CBOR comparison" OFF)
if(CF_FORMAT_CBOR_PROJECTION_PILOT)
  if(BUILD_SHARED_LIBS OR NOT CF_WITH_CBOR)
    message(FATAL_ERROR "The CBOR comparison requires a static library with CBOR")
  endif()
  target_compile_definitions(configforge_serialize PRIVATE CF_CBOR_PROJECTION_PILOT=1)
  target_compile_definitions(cf_format_modes PRIVATE CF_CBOR_PROJECTION_PILOT=1)
  target_include_directories(cf_format_modes PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../lib/serialize/src")
endif()
option(CF_FORMAT_MODES_REQUIRE_COVERAGE "Require all pilot codecs, except optional XML" OFF)
if(CF_FORMAT_MODES_REQUIRE_COVERAGE)
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
else()
  find_package(Python3 COMPONENTS Interpreter QUIET)
endif()
set(_coverage_args "")
if(CF_FORMAT_MODES_REQUIRE_COVERAGE)
  if(CF_WITH_XML)
    set(_coverage_args ",")
  else()
    set(_coverage_args "xml")
  endif()
endif()
if(Python3_Interpreter_FOUND)
  add_test(
    NAME bench.format_modes.contract
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/contract.py"
            $<TARGET_FILE:cf_format_modes> ${_coverage_args})
  if(CF_FORMAT_CBOR_PROJECTION_PILOT)
    add_test(
      NAME bench.format_modes.cbor_chunks
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/cbor_chunks.py"
              $<TARGET_FILE:cf_format_modes>)
  endif()
  add_test(
    NAME bench.format_modes.tlv_slots
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tlv_slots.py"
            $<TARGET_FILE:cf_format_modes>)
endif()
