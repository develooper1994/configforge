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
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
  add_test(
    NAME bench.format_modes.contract
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/contract.py"
            $<TARGET_FILE:cf_format_modes>)
  add_test(
    NAME bench.format_modes.tlv_slots
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tlv_slots.py"
            $<TARGET_FILE:cf_format_modes>)
endif()
