add_test(
  NAME recipes.schema
  COMMAND
    ${CMAKE_COMMAND} -DGEN=$<TARGET_FILE:configforge_gen>
    "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/schema" -P
    "${CMAKE_CURRENT_SOURCE_DIR}/schema.cmake")
set_tests_properties(recipes.schema PROPERTIES WORKING_DIRECTORY
                                               "${CMAKE_CURRENT_SOURCE_DIR}")

find_package(Python3 QUIET COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
  foreach(tool yaml taplo jq conftest)
    add_test(
      NAME recipes.${tool}
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/verify.py"
              "${tool}" $<TARGET_FILE:configforge_gen>)
    set_tests_properties(recipes.${tool} PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT
                                                    60)
  endforeach()
else()
  message(STATUS "skipped: Python 3 not found (external recipe tests)")
endif()
