# The documentation's playground (G-8, D-162): the library as the page calls it.
# A host build gains its test; one with cmake/toolchains/wasm32-wasi.cmake
# gains playground.wasm, which the documentation's workflow puts beside the
# page.
set(CMAKE_C_CLANG_TIDY "")

if(CMAKE_SYSTEM_NAME STREQUAL "WASI")
  add_executable(playground playground.c)
  set_target_properties(playground PROPERTIES SUFFIX .wasm)
  # A reactor: functions to call, no main.
  target_link_libraries(playground PRIVATE configforge -mexec-model=reactor
                                           -Wl,--gc-sections -Wl,--strip-all)
  if(NODE_EXE)
    add_test(
      NAME playground.node
      COMMAND
        ${NODE_EXE} ${CMAKE_SOURCE_DIR}/scripts/check/playground_node.mjs
        $<TARGET_FILE:playground>)
  endif()
endif()

if(CF_WITH_TOML
   AND CF_WITH_SCHEMA
   AND NOT CMAKE_SYSTEM_NAME STREQUAL "WASI")
  add_executable(test_play playground.c test_play.c)
  target_link_libraries(test_play PRIVATE configforge)
  set_target_properties(
    test_play
    PROPERTIES C_STANDARD 90
               C_STANDARD_REQUIRED ON
               C_EXTENSIONS OFF)
  configforge_apply_warnings(test_play)
  configforge_apply_analysis(test_play)
  add_test(NAME playground.host COMMAND test_play)
endif()
