set(CF_SERIALIZE_PROJECT ON)
set(CF_GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
list(APPEND CMAKE_MODULE_PATH "${CF_REPO_ROOT}/cmake")
include(ConfigForgeOptions)

# These are capabilities of full ConfigForge, not of this SDK. Keep the
# standalone build's header honest without changing the parent's cache.
foreach(
  feature
  SQLITE
  PREFERENCES
  DIR
  DOTENV
  IMAGE
  REPORT
  WRITEBACK
  CXX)
  set(CF_WITH_${feature} OFF)
endforeach()
set(CF_WAKE_KQUEUE OFF)

include(GNUInstallDirs)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  include(CTest)
endif()
include(ConfigForgeCVersion)
include(ConfigForgeCompiler)
include(ConfigForgeAnalysis)
include(ConfigForgeComponent)
include(ConfigForgeSerialize)

# Called once, after this directory has declared its configured sources.
macro(cf_serialize_target)
  if(TARGET ConfigForge::configforge OR TARGET
                                        ConfigForge::configforge_serialize)
    message(
      FATAL_ERROR
        "Another ConfigForge target already exposes serialization. Choose one provider."
    )
  endif()
  option(BUILD_SHARED_LIBS "Build shared libraries instead of static ones" OFF)
  if(WIN32
     AND BUILD_SHARED_LIBS
     AND NOT CMAKE_RUNTIME_OUTPUT_DIRECTORY)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/bin")
  endif()
  add_library(configforge_serialize ${cf_serialize_sources})
  add_library(ConfigForge::configforge_serialize ALIAS configforge_serialize)
  set_property(
    TARGET configforge_serialize
    PROPERTY CF_SERIALIZE_PROVIDER
    source)
  target_include_directories(
    configforge_serialize
    PUBLIC $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
  target_compile_definitions(configforge_serialize PRIVATE CF_BUILDING_LIBRARY=1
                                                           CF_INTERNAL_API=1)
  set_target_properties(
    configforge_serialize
    PROPERTIES VERSION "${PROJECT_VERSION}"
               SOVERSION "${PROJECT_VERSION_MAJOR}"
               C_VISIBILITY_PRESET hidden
               C_STANDARD 90
               C_STANDARD_REQUIRED ON
               C_EXTENSIONS OFF)
  configforge_apply_warnings(configforge_serialize)
  configforge_apply_hardening(configforge_serialize)
  configforge_generate_options(configforge_serialize)
  # The generated public header describes the ABI. Do not impose the
  # implementation's feature -D flags on unrelated application targets.
  configforge_apply_options(configforge_serialize PRIVATE)
  configforge_apply_analysis(configforge_serialize)

  # Use the same component-level serialization leaf lists as the full build.
  # These directories own the files; standalone does not add the config layer.
  include("${CF_REPO_ROOT}/lib/lanes/lanes_sources.cmake")
  target_sources(configforge_serialize PRIVATE ${LANES_SOURCES})
  target_include_directories(configforge_serialize
                             PRIVATE "${CF_REPO_ROOT}/lib/lanes/include")
  target_compile_definitions(
    configforge_serialize PRIVATE LANES_PREFIX_CF=1 LANES_BUILDING_LIBRARY=1
                                  ${LANES_DEFINITIONS})
  foreach(
    component
    port
    numeric
    base
    text
    platform)
    add_subdirectory("${CF_REPO_ROOT}/lib/${component}"
                     "${CMAKE_CURRENT_BINARY_DIR}/${component}")
  endforeach()
endmacro()
