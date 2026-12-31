find_path(CF_JQ_INCLUDE_DIR jq.h)
find_library(CF_JQ_LIBRARY NAMES jq libjq)
if(NOT CF_JQ_INCLUDE_DIR OR NOT CF_JQ_LIBRARY)
  message(
    FATAL_ERROR "CF_WITH_JQ needs libjq 1.7 or later (headers and library)")
endif()
include(CheckCSourceCompiles)
include(CheckCSourceRuns)
include(CMakePushCheckState)
cmake_push_check_state(RESET)
set(CMAKE_REQUIRED_INCLUDES "${CF_JQ_INCLUDE_DIR}")
set(CMAKE_REQUIRED_LIBRARIES "${CF_JQ_LIBRARY}")
set(jq_literal_probe
    "#include <jq.h>
   #include <string.h>
   int main(void) {
     jv n = jv_number_with_literal(\"9007199254740993\");
     int ok = jv_number_has_literal(n) &&
              strcmp(jv_number_get_literal(n), \"9007199254740993\") == 0;
     jv_free(n);
     return ok ? 0 : 1;
   }")
unset(CF_JQ_LITERAL_API CACHE)
if(CMAKE_CROSSCOMPILING)
  check_c_source_compiles("${jq_literal_probe}" CF_JQ_LITERAL_API)
else()
  check_c_source_runs("${jq_literal_probe}" CF_JQ_LITERAL_API)
endif()
cmake_pop_check_state()
if(NOT CF_JQ_LITERAL_API)
  message(
    FATAL_ERROR "CF_WITH_JQ needs libjq with the jq 1.7 literal-number API")
endif()

add_executable(configforge_jq main.c limits.c ../args.c)
target_compile_definitions(configforge_jq PRIVATE CF_INTERNAL_API=1)
target_include_directories(configforge_jq SYSTEM PRIVATE "${CF_JQ_INCLUDE_DIR}")
target_link_libraries(configforge_jq PRIVATE configforge_serialize
                                             "${CF_JQ_LIBRARY}")
set_target_properties(
  configforge_jq
  PROPERTIES OUTPUT_NAME configforge-jq
             RUNTIME_OUTPUT_DIRECTORY "${CF_TOOLS_DIR}"
             C_STANDARD 90
             C_STANDARD_REQUIRED ON
             C_EXTENSIONS OFF
             INSTALL_RPATH "$ORIGIN/../${CMAKE_INSTALL_LIBDIR}")
configforge_apply_warnings(configforge_jq)
configforge_apply_hardening(configforge_jq)
configforge_apply_analysis(configforge_jq)

string(TIMESTAMP CF_JQ_SBOM_CREATED "%Y-%m-%dT%H:%M:%SZ" UTC)
configure_file(configforge-jq.spdx.json.in configforge-jq.spdx.json @ONLY)
install(
  FILES "${CMAKE_CURRENT_BINARY_DIR}/configforge-jq.spdx.json"
  DESTINATION "${CMAKE_INSTALL_DATADIR}/doc/configforge"
  COMPONENT tools)
