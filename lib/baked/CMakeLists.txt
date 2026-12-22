# The reader of a configuration baked into the program (D-208): constant
# tables that `configforge gen build --target c-baked` wrote.
cmake_minimum_required(VERSION 3.10)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  project(cf_baked C)
  include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/ConfigForgeOptions.cmake)
endif()
include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/ConfigForgeComponent.cmake)

cf_component(baked DEPENDS port SOURCES src/baked.c)

# In the whole project it is a library of its own besides, for a program that
# links nothing else of ConfigForge.
if(CF_WHOLE_PROJECT)
  add_library(configforge_baked STATIC src/baked.c)
  foreach(c baked port)
    target_include_directories(
      configforge_baked
      PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_LIST_DIR}/../${c}/include>)
  endforeach()
  target_include_directories(
    configforge_baked PUBLIC $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
  target_compile_definitions(configforge_baked PUBLIC CF_LINKS_STATIC=1)
  configforge_apply_options(configforge_baked)
  configforge_apply_warnings(configforge_baked)
  configforge_apply_hardening(configforge_baked)
  configforge_apply_analysis(configforge_baked)
  set_target_properties(
    configforge_baked
    PROPERTIES C_STANDARD 90
               C_STANDARD_REQUIRED ON
               C_EXTENSIONS OFF)
endif()
