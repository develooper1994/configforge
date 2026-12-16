# Opt-in laboratory target; never installed or used by the normal CLI.
add_executable(cf_json_modes runner.c)
target_compile_definitions(cf_json_modes PRIVATE CF_INTERNAL_API=1)
target_include_directories(cf_json_modes PRIVATE "${CMAKE_SOURCE_DIR}")
target_link_libraries(cf_json_modes PRIVATE configforge_serialize)
configforge_apply_warnings(cf_json_modes)

if(CF_BUILD_TESTING)
  find_package(PythonInterp 3.8 REQUIRED)
  add_test(
    NAME bench.json_modes.contract
    COMMAND "${PYTHON_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/check_modes.py"
            $<TARGET_FILE:cf_json_modes> "${CF_MAX_DEPTH}")
  add_executable(cf_json_auto_policy test-route.c)
  configforge_apply_warnings(cf_json_auto_policy)
  add_test(NAME bench.json_modes.auto_policy COMMAND cf_json_auto_policy)
  add_test(
    NAME bench.json_modes.auto_contract
    COMMAND "${PYTHON_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/check-auto.py"
            $<TARGET_FILE:cf_json_modes>)
endif()
