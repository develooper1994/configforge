
# Post-release experiment: install only the serialization SDK as one
# optional component. Do not add it to plain cmake --install.
option(CF_EXPERIMENT_SERIALIZE_COMPONENT "Stage the serialization-only SDK prototype" OFF)
if(CF_EXPERIMENT_SERIALIZE_COMPONENT)
  install(
    TARGETS configforge_serialize
    EXPORT ConfigForgeSerializeTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT serialization EXCLUDE_FROM_ALL
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT serialization EXCLUDE_FROM_ALL
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT serialization EXCLUDE_FROM_ALL)

  foreach(cf_inc lib/port/include/ lib/numeric/include/ lib/text/include/
                 lib/base/include/ lib/platform/include/ lib/serialize/include/)
    install(
      DIRECTORY ${cf_inc}
      DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
      COMPONENT serialization EXCLUDE_FROM_ALL
      PATTERN "cf_build_options.h" EXCLUDE)
  endforeach()

  install(FILES "${CMAKE_BINARY_DIR}/generated/configforge/cf_build_options.h"
          DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/configforge
          COMPONENT serialization EXCLUDE_FROM_ALL)
  install(FILES "${CF_REPO_ROOT}/LICENSE"
          DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/configforge-serialize
          COMPONENT serialization EXCLUDE_FROM_ALL)
  set(cf_serialize_cmake_dir "${CMAKE_INSTALL_LIBDIR}/cmake/ConfigForgeSerialize")
  file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/ConfigForgeSerializeConfig.cmake"
       "include(\"\${CMAKE_CURRENT_LIST_DIR}/ConfigForgeSerializeTargets.cmake\")\n")
  write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/ConfigForgeSerializeConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion)
  install(EXPORT ConfigForgeSerializeTargets
          NAMESPACE ConfigForgeSerialize::
          DESTINATION "${cf_serialize_cmake_dir}"
          COMPONENT serialization EXCLUDE_FROM_ALL)
  install(FILES "${CMAKE_CURRENT_BINARY_DIR}/ConfigForgeSerializeConfig.cmake"
                "${CMAKE_CURRENT_BINARY_DIR}/ConfigForgeSerializeConfigVersion.cmake"
          DESTINATION "${cf_serialize_cmake_dir}"
          COMPONENT serialization EXCLUDE_FROM_ALL)
  install(FILES "${CMAKE_CURRENT_BINARY_DIR}/configforge_serialize.pc"
          DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig
          COMPONENT serialization EXCLUDE_FROM_ALL)
endif()
