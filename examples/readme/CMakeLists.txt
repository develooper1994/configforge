# The README's program (README.md quotes why.c and why.expected; gate.start
# compares them).
if(CF_WITH_TOML)
  add_executable(why why.c)
  target_link_libraries(why PRIVATE configforge)
  set_target_properties(
    why
    PROPERTIES C_STANDARD 90
               C_STANDARD_REQUIRED ON
               C_EXTENSIONS OFF)
  configforge_apply_warnings(why)
  configforge_apply_analysis(why)
  add_test(
    NAME example.readme
    COMMAND
      ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:why>
      -DDIR=${CMAKE_CURRENT_BINARY_DIR}/why-run
      -DINPUTS=${CMAKE_CURRENT_SOURCE_DIR}/app.toml
      -DARGS=--server.port=7000|||--cf.explain=server.port
      -DSET=MYAPP_SERVER__PORT=9090
      -DEXPECT_FILE=${CMAKE_CURRENT_SOURCE_DIR}/why.expected -P
      ${PROJECT_SOURCE_DIR}/examples/exact.cmake)
endif()
