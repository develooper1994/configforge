include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

if(SKBUILD)
  if(NOT BUILD_SHARED_LIBS)
    message(FATAL_ERROR "The Python wheel needs BUILD_SHARED_LIBS=ON")
  endif()
  set(wheel_library "configforge${CMAKE_SHARED_LIBRARY_SUFFIX}")
  if(NOT WIN32)
    set(wheel_library "lib${wheel_library}")
  endif()
  install(
    FILES "$<TARGET_FILE:configforge>"
    DESTINATION configforge
    RENAME "${wheel_library}"
    COMPONENT python)
  install(
    FILES "${CF_REPO_ROOT}/bindings/python/src/configforge_doctor.py"
    DESTINATION .
    COMPONENT python)
endif()

install(
  TARGETS configforge configforge_serialize configforge_baked
  EXPORT ConfigForgeTargets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
# Doctor's rules, for a program that lints itself (cf_doctor.h):
# ConfigForge::configforge_doctor, in the same package.
if(TARGET configforge_doctor)
  install(
    TARGETS configforge_doctor
    EXPORT ConfigForgeTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
endif()

# The source tree's cf_build_options.h holds defaults; the installed one
# has to hold this build's actual values. Installing the defaults would
# let a consumer compiled with a plain -I disagree with the library
# about CF_WITH_REAL, which changes the size of cf_value.
#
# The explicit install below would win on declaration order anyway. The
# exclusion is here so that it does not have to: a correctness that
# depends on the order of two install() calls is a correctness nobody
# will preserve through the next edit.
set(cf_includes
    lib/port/include/
    lib/numeric/include/
    lib/text/include/
    lib/base/include/
    lib/platform/include/
    lib/serialize/include/
    lib/compress/include/
    lib/baked/include/
    lib/config/include/
    lib/cxx/include/)
# A header goes with its library: a build without Doctor's rules has neither.
if(TARGET configforge_doctor)
  list(APPEND cf_includes doctor/include/)
endif()
foreach(cf_inc IN LISTS cf_includes)
  install(
    DIRECTORY ${cf_inc}
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
    PATTERN "cf_build_options.h" EXCLUDE)
endforeach()

# The licence travels with the headers, which are a source distribution.
install(FILES "${CF_REPO_ROOT}/LICENSE"
        DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/configforge)
install(FILES "${CF_BUILD_ROOT}/generated/configforge/cf_build_options.h"
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/configforge)

install(
  EXPORT ConfigForgeTargets
  FILE ConfigForgeTargets.cmake
  NAMESPACE ConfigForge::
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/ConfigForge)

write_basic_package_version_file(
  "${CMAKE_CURRENT_BINARY_DIR}/ConfigForgeConfigVersion.cmake"
  VERSION ${PROJECT_VERSION}
  COMPATIBILITY SameMajorVersion)

configure_package_config_file(
  "${CF_REPO_ROOT}/cmake/templates/ConfigForgeConfig.cmake.in"
  "${CMAKE_CURRENT_BINARY_DIR}/ConfigForgeConfig.cmake"
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/ConfigForge)

install(FILES "${CMAKE_CURRENT_BINARY_DIR}/ConfigForgeConfig.cmake"
              "${CMAKE_CURRENT_BINARY_DIR}/ConfigForgeConfigVersion.cmake"
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/ConfigForge)

# For a build that is not CMake: make, meson, autotools and a hand-written
# command line all ask pkg-config. The prefix is found from where the
# file is installed, so an install moved with --prefix still works.
#
# Counted rather than computed with file(RELATIVE_PATH), which needs a
# full path and "/" is not one on Windows. A directory configured as an
# absolute path cannot move with the prefix, so it is written as it is.
set(CF_PC_PREFIX "\${pcfiledir}")
string(REPLACE "/" ";" levels "${CMAKE_INSTALL_LIBDIR}/pkgconfig")
foreach(level ${levels})
  string(APPEND CF_PC_PREFIX "/..")
endforeach()
if(IS_ABSOLUTE "${CMAKE_INSTALL_LIBDIR}")
  set(CF_PC_PREFIX "${CMAKE_INSTALL_PREFIX}")
endif()
foreach(dir LIBDIR INCLUDEDIR)
  if(IS_ABSOLUTE "${CMAKE_INSTALL_${dir}}")
    set(CF_PC_${dir} "${CMAKE_INSTALL_${dir}}")
  else()
    set(CF_PC_${dir} "\${prefix}/${CMAKE_INSTALL_${dir}}")
  endif()
endforeach()
# What a static link needs besides the library: the YAML parser, when
# YAML is in and read by another library. libfyaml is a pkg-config requirement,
# with its least version, so that pkg-config refuses an older one rather
# than link it (D-62); libyaml's packages agree on no .pc name.
set(CF_PC_LIBS_PRIVATE "")
set(CF_PC_REQUIRES_PRIVATE "")
if(CF_WITH_YAML AND _CF_YAML_LIBFYAML)
  set(CF_PC_REQUIRES_PRIVATE "libfyaml >= ${_CF_FYAML_MIN}")
elseif(CF_WITH_YAML AND _CF_YAML_LIBYAML)
  string(APPEND CF_PC_LIBS_PRIVATE " -lyaml")
endif()
# The serialization library's list is that one less SQLite: the store is
# not in it.
set(CF_PC_SERIALIZE_LIBS_PRIVATE "${CF_PC_LIBS_PRIVATE}")
if(CF_WITH_ZLIB)
  string(APPEND CF_PC_LIBS_PRIVATE " -lz")
endif()
if(CF_WITH_ZSTD)
  string(APPEND CF_PC_LIBS_PRIVATE " -lzstd")
endif()
if(CF_WITH_LZMA)
  string(APPEND CF_PC_LIBS_PRIVATE " -llzma")
endif()
if(CF_WITH_LZ4)
  string(APPEND CF_PC_LIBS_PRIVATE " -llz4")
endif()
if(CF_WITH_SQLITE)
  string(APPEND CF_PC_LIBS_PRIVATE " -lsqlite3")
endif()
if(CF_WITH_PREFERENCES AND APPLE)
  string(APPEND CF_PC_LIBS_PRIVATE " -framework CoreFoundation")
  string(APPEND CF_PC_SERIALIZE_LIBS_PRIVATE " -framework CoreFoundation")
endif()
# Winsock: win32.c's descriptor functions (C-10c-m), in the configuration
# library only; the serialization library has no win32.c.
if(WIN32 AND NOT CF_PLATFORM STREQUAL "none")
  string(APPEND CF_PC_LIBS_PRIVATE " -lws2_32")
endif()
string(STRIP "${CF_PC_LIBS_PRIVATE}" CF_PC_LIBS_PRIVATE)
string(STRIP "${CF_PC_SERIALIZE_LIBS_PRIVATE}" CF_PC_SERIALIZE_LIBS_PRIVATE)
configure_file("${CF_REPO_ROOT}/cmake/templates/configforge.pc.in"
               "${CMAKE_CURRENT_BINARY_DIR}/configforge.pc" @ONLY)
configure_file("${CF_REPO_ROOT}/cmake/templates/configforge_serialize.pc.in"
               "${CMAKE_CURRENT_BINARY_DIR}/configforge_serialize.pc" @ONLY)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/configforge.pc"
              "${CMAKE_CURRENT_BINARY_DIR}/configforge_serialize.pc"
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig)
