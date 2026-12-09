cmake_minimum_required(VERSION 3.10)
project(WarningProbe C)

include("${CF_SRC}/cmake/ConfigForgeCompiler.cmake")
set(unknown "-Wconfigforge-not-a-real-warning")
unset(CF_HAS_Wall CACHE)
unset(CF_HAS_Wconfigforge_not_a_real_warning CACHE)
configforge_supported_flags(actual "-Wall" "${unknown}")
if(NOT actual STREQUAL "-Wall" OR NOT CF_SKIPPED_FLAGS STREQUAL unknown)
  message(
    FATAL_ERROR
      "warning probe: accepted '${actual}', skipped '${CF_SKIPPED_FLAGS}'")
endif()

# The real CMake check can reject an unknown Clang warning by matching its
# output even without -Werror. Independently observe what the helper passes
# to the checker, so that the real result alone cannot hide that regression.
function(check_c_compiler_flag flag result)
  separate_arguments(required NATIVE_COMMAND "${CMAKE_REQUIRED_FLAGS}")
  if(NOT "-Werror" IN_LIST required)
    message(FATAL_ERROR "warning probe: missing -Werror for ${flag}")
  endif()
  set(${result}
      TRUE
      PARENT_SCOPE)
endfunction()

configforge_supported_flags(observed "-Wextra")
if(NOT observed STREQUAL "-Wextra")
  message(FATAL_ERROR "warning probe: observation did not reach the checker")
endif()
