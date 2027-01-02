# The programs built by themselves (D-345): the installed ConfigForge is found, what it
# was built with is read from its cf_build_options.h, and the flags that this
# repository builds itself with are left to the one who builds.
find_package(ConfigForge REQUIRED)

set(CF_BUILD_ROOT "${CMAKE_BINARY_DIR}")
get_target_property(apart_include ConfigForge::configforge
                    INTERFACE_INCLUDE_DIRECTORIES)
find_file(
  CF_APART_OPTIONS configforge/cf_build_options.h
  PATHS ${apart_include}
  NO_DEFAULT_PATH)
if(NOT CF_APART_OPTIONS)
  message(FATAL_ERROR "the installed ConfigForge has no cf_build_options.h")
endif()
file(STRINGS "${CF_APART_OPTIONS}" apart_lines
     REGEX "^#[ \t]*define[ \t]+CF_WITH_[A-Z0-9_]+[ \t]+[01]([ \t]|$)")
foreach(line ${apart_lines})
  string(REGEX MATCH "CF_[A-Z0-9_]+" apart_name "${line}")
  string(REGEX REPLACE "^.*${apart_name}[ \t]+([01]).*$" "\\1" apart_value
                       "${line}")
  set(${apart_name} "${apart_value}")
endforeach()
get_target_property(apart_flags ConfigForge::configforge
                    INTERFACE_COMPILE_DEFINITIONS)
if(apart_flags MATCHES "CF_SINGLE_THREADED=1")
  set(CF_SINGLE_THREADED ON)
endif()

set(CF_TOOLS
    ""
    CACHE STRING "The programs to build (codec diff doctor gen query jq, all)")

function(configforge_apply_warnings target)
endfunction()
function(configforge_apply_hardening target)
endfunction()
function(configforge_apply_analysis target)
endfunction()
