cmake_minimum_required(VERSION 3.10)

# Check each input separately so a later file cannot mask a bad value.
function(check_file file expected)
  execute_process(
    COMMAND "${GEN}" check --schema app.schema.json "${file}"
    RESULT_VARIABLE status
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
  if(NOT status STREQUAL "${expected}")
    message(
      FATAL_ERROR
        "${file}: expected exit ${expected}, got ${status}: ${out}${err}")
  endif()
endfunction()

check_file(app.toml 0)
check_file(app.yaml 0)
check_file(policy-bad.toml 0)
check_file(bad.toml 1)
check_file(bad.yaml 1)

# The checked-in editor schema comes from the same command shown in the Guide.
file(MAKE_DIRECTORY "${WORK}")
execute_process(
  COMMAND "${GEN}" schema --from app.toml --title "Example worker pool" --out
          "${WORK}/app.schema.json" RESULT_VARIABLE status)
if(NOT status STREQUAL "0")
  message(FATAL_ERROR "could not regenerate the example schema: ${status}")
endif()
execute_process(
  COMMAND "${CMAKE_COMMAND}" -E compare_files --ignore-eol app.schema.json
          "${WORK}/app.schema.json" RESULT_VARIABLE status)
if(NOT status STREQUAL "0")
  message(FATAL_ERROR "generated editor schema differs from app.schema.json")
endif()
