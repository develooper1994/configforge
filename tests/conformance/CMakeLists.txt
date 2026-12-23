# The program the conformance run (scripts/check/conformance.py, verify's
# EXTRA=conformance) puts each suite document through. Built with the
# tests, so it compiles on every preset. The full conformance run needs a
# network to fetch its suites; the focused Java test below does not.
add_executable(conform conform.c)
target_link_libraries(conform PRIVATE configforge)
set_target_properties(
  conform
  PROPERTIES C_STANDARD 90
             C_STANDARD_REQUIRED ON
             C_EXTENSIONS OFF)
configforge_apply_warnings(conform)
configforge_apply_analysis(conform)

# The corpus of compressed documents that ask for too much or are damaged
# (Y-19). It reads one as a TOML configuration, and the build must have both.
if(CF_WITH_COMPRESS AND CF_WITH_TOML)
  cf_unit_test_executable(test_bombs configforge)
  target_include_directories(test_bombs
                             PRIVATE ${CMAKE_SOURCE_DIR}/tests/support)
  add_test(NAME conformance.bombs
           COMMAND test_bombs ${CMAKE_CURRENT_SOURCE_DIR}/bombs)
endif()

# D-134 runs a Java source file, which a runtime-only image cannot compile.
if(CF_WITH_PROPERTIES AND NOT CMAKE_CROSSCOMPILING)
  find_package(Java 11 QUIET COMPONENTS Runtime)
  find_package(Python3 QUIET COMPONENTS Interpreter)
  if(Java_FOUND AND Python3_Interpreter_FOUND)
    execute_process(
      COMMAND "${Java_JAVA_EXECUTABLE}" --list-modules
      RESULT_VARIABLE java_modules_result
      OUTPUT_VARIABLE java_modules
      ERROR_QUIET TIMEOUT 5)
  endif()
  if(java_modules_result STREQUAL "0"
     AND java_modules MATCHES "(^|\n)jdk[.]compiler(@|[\r\n]|$)")
    set(CF_TEST_PROPERTIES_JAVA TRUE PARENT_SCOPE)
    add_test(
      NAME conformance.properties_java
      COMMAND "${Python3_EXECUTABLE}"
              "${CMAKE_SOURCE_DIR}/scripts/check/conformance.py"
              --properties-java $<TARGET_FILE:conform>
              "${CMAKE_CURRENT_SOURCE_DIR}/floor.txt" "${Java_JAVA_EXECUTABLE}")
  endif()
endif()

# A codec from a shared library (conform --codec, D-68): dlopen where the
# platform has it, LoadLibrary on Windows, none under WASI.
if(UNIX AND NOT CMAKE_SYSTEM_NAME STREQUAL "WASI")
  target_compile_definitions(conform PRIVATE CONFORM_DLOPEN=1)
  target_link_libraries(conform PRIVATE ${CMAKE_DL_LIBS})
endif()

# The module that proves it, in a shared build: conform and the codecs
# it loads then use the one library, as a program and its plugin would.
# A static library is not built position-independent, so it cannot be
# linked into a module.
if(BUILD_SHARED_LIBS AND NOT CMAKE_SYSTEM_NAME STREQUAL "WASI")
  add_library(conform_codecs MODULE codec_module.c)
  target_link_libraries(conform_codecs PRIVATE configforge)
  set_target_properties(
    conform_codecs
    PROPERTIES C_STANDARD 90
               C_STANDARD_REQUIRED ON
               C_EXTENSIONS OFF)
  configforge_apply_warnings(conform_codecs)
  configforge_apply_analysis(conform_codecs)
  set(data ${CMAKE_CURRENT_SOURCE_DIR}/data)
  add_test(NAME conformance.codec_kv
           COMMAND conform kv ${data}/module.kv --keys --codec
                   $<TARGET_FILE:conform_codecs> conform_kv)
  set_tests_properties(
    conformance.codec_kv PROPERTIES PASS_REGULAR_EXPRESSION
                                    "server.port\tuntyped\t9443")
  if(CF_WITH_JSON)
    add_test(NAME conformance.codec_json
             COMMAND conform json ${data}/module.json --keys --codec
                     $<TARGET_FILE:conform_codecs> conform_json)
    set_tests_properties(
      conformance.codec_json PROPERTIES PASS_REGULAR_EXPRESSION
                                        "server.port\tint\t9443")
  endif()
  add_test(NAME conformance.codec_missing
           COMMAND conform kv ${data}/module.kv --codec
                   $<TARGET_FILE:conform_codecs> no_such_codec)
  set_tests_properties(conformance.codec_missing PROPERTIES WILL_FAIL TRUE)
endif()
