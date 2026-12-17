# Strict flags only on the actual program and its private serialization build,
# never on CMake compiler probes or unrelated tests.
function(pgo_preview_flags)
  if(NOT DEFINED CF_PREVIEW_PROFILE_MODE)
    message(FATAL_ERROR "Missing PGO preview mode")
  endif()
  foreach(target configforge_serialize configforge_codec)
    if(NOT TARGET ${target})
      message(FATAL_ERROR "Missing preview target: ${target}")
    endif()
    if(CF_PREVIEW_PROFILE_MODE STREQUAL "generate")
      target_compile_options(${target} PRIVATE -fprofile-generate)
    elseif(CF_PREVIEW_PROFILE_MODE STREQUAL "use")
      target_compile_options(${target} PRIVATE
        "-fprofile-use=${CF_PREVIEW_PROFILE}"
        -Werror=profile-instr-out-of-date -Werror=profile-instr-unprofiled)
    endif()
  endforeach()
  if(CF_PREVIEW_PROFILE_MODE STREQUAL "generate")
    target_link_options(configforge_codec PRIVATE -fprofile-generate)
  elseif(CF_PREVIEW_PROFILE_MODE STREQUAL "use")
    target_link_options(configforge_codec PRIVATE "-fprofile-use=${CF_PREVIEW_PROFILE}"
      -Werror=profile-instr-out-of-date -Werror=profile-instr-unprofiled)
  elseif(NOT CF_PREVIEW_PROFILE_MODE STREQUAL "baseline")
    message(FATAL_ERROR "Invalid PGO mode")
  endif()
endfunction()
cmake_language(DEFER CALL pgo_preview_flags)
