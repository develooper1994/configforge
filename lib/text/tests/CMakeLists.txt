cf_component_tests(text)
cf_unit_tests(test_text test_text_space test_text_vector test_text_vector_sixteen test_regex)

# The words' scans are inlined over a block of the text's own size, and GCC's analyzer
# takes `end - p` there for any number, so it reports a word read from a block of one
# byte. The sanitizers run the same calls and see none.
if(CF_ANALYZER AND CMAKE_C_COMPILER_ID STREQUAL "GNU")
  set_source_files_properties(
    test_text_vector.c test_text_vector_sixteen.c PROPERTIES COMPILE_OPTIONS -Wno-analyzer-out-of-bounds)
endif()
