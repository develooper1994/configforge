# One directory per component (D-100). Each declares itself with
# cf_component, which adds its sources to configforge, and the ones the
# serialization library is made of to configforge_serialize too, as the
# order here says: a component uses only the ones before it.
#
# lanes is first and is not ConfigForge's (D-101): its own build file reads
# nothing of ours and so cannot call cf_component. What ConfigForge adds to
# the targets it makes - the warnings, the sanitizers and the rest of the
# analysis builds - is added by the function it calls for each, and the
# layering gate is told of it here, with no dependency.
function(lanes_configure_target tgt)
  configforge_apply_warnings(${tgt})
  configforge_apply_analysis(${tgt})
  # Its test programs are checked as ConfigForge's are (cf_unit_tests).
  get_target_property(kind ${tgt} TYPE)
  if(kind STREQUAL "EXECUTABLE" AND CF_CPPCHECK_TESTS)
    set_target_properties(${tgt} PROPERTIES C_CPPCHECK "${CF_CPPCHECK_TESTS}")
  endif()
endfunction()
add_subdirectory(lanes)
cf_component_record(lanes)

# Nothing of ours calls it, so it is in neither library (D-258): it is built
# here for its own tests and for `cf_bench lanes`.

add_subdirectory(port)
add_subdirectory(numeric)
add_subdirectory(base)
add_subdirectory(text)
add_subdirectory(platform)
add_subdirectory(serialize)
# Optional, and off by default (D-221 point 6b): nothing of it is compiled
# unless a build asks for it.
foreach(method ZLIB ZSTD)
  if(CF_WITH_${method} AND NOT CF_WITH_COMPRESS)
    message(FATAL_ERROR "CF_WITH_${method} needs CF_WITH_COMPRESS")
  endif()
endforeach()
if(CF_WITH_COMPRESS)
  add_subdirectory(compress)
else()
  # The layering gate reads the sources, whatever the build compiles.
  cf_component_record(compress DEPENDS port numeric base)
endif()
add_subdirectory(baked)
add_subdirectory(config)
add_subdirectory(cxx)
