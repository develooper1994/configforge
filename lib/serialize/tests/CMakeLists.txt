# The serialization library alone is the one unit test of this component
# that is not config's: it includes cf_serialize.h and nothing above it.
cf_component_tests(serialize configforge_serialize)

# D-109: what each format can hold, held to what its codec says.
cf_unit_tests(test_holds test_text_escape test_oom_decode test_dom test_insitu test_lazy
              test_stream test_inplace test_csv test_jsonl test_html test_place
              test_stream_native)
# Under Valgrind on a slow machine its reads, each document cut at each byte, take
# about as long as verify.cmake lets a test run, 900 seconds. None of them is left out.
set_tests_properties(unit.test_stream_native PROPERTIES TIMEOUT 2400)
# A reader from outside keeps the build's levels, and test_dom goes past them.
foreach(backend LIBYAML LIBFYAML)
  if(_CF_YAML_${backend} AND TARGET test_dom)
    target_compile_definitions(test_dom PRIVATE CF_YAML_${backend}=1)
  endif()
endforeach()
# M-14: it reads tests/codec/pairs.manifest and its documents from the root.
set_tests_properties(unit.test_dom PROPERTIES WORKING_DIRECTORY
                                                ${CMAKE_CURRENT_SOURCE_DIR}/../../..)
# It holds window.c itself, whose functions are then not a DLL's.
target_compile_definitions(test_place PRIVATE CF_LINKS_STATIC=1)
# M-16: it reads its JSON documents from the source root.
set_tests_properties(unit.test_insitu PROPERTIES WORKING_DIRECTORY
                                                  ${CMAKE_CURRENT_SOURCE_DIR}/../../..)
# A-7: its YAML cases are the built-in parser's, as YAML's stream is: the
# tests must know when libyaml or libfyaml reads instead.
if(_CF_YAML_LIBYAML)
  target_compile_definitions(test_holds PRIVATE CF_YAML_LIBYAML=1)
  target_compile_definitions(test_text_escape PRIVATE CF_YAML_LIBYAML=1)
endif()
if(_CF_YAML_LIBFYAML)
  target_compile_definitions(test_holds PRIVATE CF_YAML_LIBFYAML=1)
  target_compile_definitions(test_text_escape PRIVATE CF_YAML_LIBFYAML=1)
endif()

# D-90: a program linked to
# the serialization library and nothing else, which includes one header. An
# unresolved symbol fails its link, naming what the library lacks.
if(CF_WITH_JSON)
  add_executable(test_serialize_alone test_serialize_alone.c)
  target_link_libraries(test_serialize_alone PRIVATE ${CF_TEST_LIB})
  set_target_properties(
    test_serialize_alone
    PROPERTIES C_STANDARD 90
               C_STANDARD_REQUIRED ON
               C_EXTENSIONS OFF)
  configforge_apply_warnings(test_serialize_alone)
  configforge_apply_analysis(test_serialize_alone)
  if(CF_CPPCHECK_TESTS)
    set_target_properties(test_serialize_alone
                          PROPERTIES C_CPPCHECK "${CF_CPPCHECK_TESTS}")
  endif()
  add_test(NAME unit.serialize_alone COMMAND test_serialize_alone)
endif()
