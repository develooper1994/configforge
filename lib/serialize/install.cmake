# The standalone SDK has a distinct package name but the same target name
# as the full ConfigForge package. Consumers should choose one provider.
include(CMakePackageConfigHelpers)

install(
  TARGETS configforge_serialize
  EXPORT ConfigForgeSerializeTargets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(
  EXPORT ConfigForgeSerializeTargets
  NAMESPACE ConfigForge::
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/ConfigForgeSerialize)

# Included by cf_error.h and cf_value.h to declare the public enums.
list(
  APPEND
  CF_SERIALIZE_HEADERS
  cf_code.def
  cf_reason.def
  cf_type.def)
foreach(header IN LISTS CF_SERIALIZE_HEADERS)
  if(header STREQUAL "cf_build_options.h")
    set(header_path "${CF_GENERATED_DIR}/configforge/${header}")
  else()
    unset(header_path)
    foreach(
      component
      port
      numeric
      base
      text
      platform
      serialize)
      set(candidate
          "${CF_REPO_ROOT}/lib/${component}/include/configforge/${header}")
      if(EXISTS "${candidate}")
        set(header_path "${candidate}")
        break()
      endif()
    endforeach()
    if(NOT DEFINED header_path)
      message(FATAL_ERROR "Missing serialization public header: ${header}")
    endif()
  endif()
  install(FILES "${header_path}"
          DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/configforge")
endforeach()
install(FILES "${CF_REPO_ROOT}/LICENSE"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/doc/configforge-serialize")

set(CF_SERIALIZE_STATIC ON)
if(BUILD_SHARED_LIBS)
  set(CF_SERIALIZE_STATIC OFF)
endif()
set(CF_SERIALIZE_EXPAT OFF)
if(CF_WITH_XML)
  set(CF_SERIALIZE_EXPAT ON)
endif()
set(package_dir "${CMAKE_INSTALL_LIBDIR}/cmake/ConfigForgeSerialize")
configure_package_config_file(
  "${CMAKE_CURRENT_LIST_DIR}/ConfigForgeSerializeConfig.cmake.in"
  "${CMAKE_CURRENT_BINARY_DIR}/ConfigForgeSerializeConfig.cmake"
  INSTALL_DESTINATION "${package_dir}")
write_basic_package_version_file(
  "${CMAKE_CURRENT_BINARY_DIR}/ConfigForgeSerializeConfigVersion.cmake"
  VERSION "${PROJECT_VERSION}"
  COMPATIBILITY SameMajorVersion)
install(
  FILES "${CMAKE_CURRENT_BINARY_DIR}/ConfigForgeSerializeConfig.cmake"
        "${CMAKE_CURRENT_BINARY_DIR}/ConfigForgeSerializeConfigVersion.cmake"
  DESTINATION "${package_dir}")
