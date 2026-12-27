# The recipes of docs/AI.md: built and run, their whole output compared with
# the .expected file the page quotes (gate.start compares the page with them).

# ai_recipe(<name> <source> <args> <input>): no arguments or input is "".
function(ai_recipe name source args input)
  add_executable(ai_${name} ${source})
  target_link_libraries(ai_${name} PRIVATE configforge)
  if(source MATCHES "[.]c$")
    set_target_properties(
      ai_${name}
      PROPERTIES C_STANDARD 90
                 C_STANDARD_REQUIRED ON
                 C_EXTENSIONS OFF)
    configforge_apply_warnings(ai_${name})
    configforge_apply_analysis(ai_${name})
  endif()
  add_test(
    NAME example.ai.${name}
    COMMAND
      ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:ai_${name}>
      -DDIR=${CMAKE_CURRENT_BINARY_DIR}/${name}-run -DINPUTS=${input}
      -DARGS=${args}
      -DEXPECT_FILE=${CMAKE_CURRENT_SOURCE_DIR}/${name}.expected -P
      ${PROJECT_SOURCE_DIR}/examples/exact.cmake)
endfunction()

set(service ${CMAKE_CURRENT_SOURCE_DIR}/data/service.toml)

ai_recipe(read read.c "" "")
ai_recipe(contract contract.c "" "")
if(CF_WITH_TOML)
  ai_recipe(explain explain.c "" ${service})
  ai_recipe(list list.c "" ${service})
  ai_recipe(reload reload.c "" "")
endif()
if(CF_WITH_TOML
   AND CF_WITH_DOCEDIT
   AND CF_WITH_EMIT)
  ai_recipe(edit edit.c "" ${service})
endif()
if(CF_WITH_TOML
   AND CF_WITH_JSON
   AND CF_WITH_DOM
   AND CF_WITH_EMIT)
  ai_recipe(convert convert.c "" "")
endif()
if(CF_WITH_JSON
   AND CF_WITH_EMIT
   AND CF_WITH_WRITEBACK)
  ai_recipe(save save.c "" "")
endif()
if(CF_WITH_CXX)
  ai_recipe(typed typed.cpp --server.port=7000 "")
endif()

if(BUILD_SHARED_LIBS)
  find_package(
    Python3
    COMPONENTS Interpreter
    QUIET)
  if(Python3_Interpreter_FOUND)
    string(
      CONCAT python_args
             "-E|||env|||CONFIGFORGE_LIB=$<TARGET_FILE:configforge>"
             "|||PYTHONPATH=${PROJECT_SOURCE_DIR}/bindings/python/src"
             "|||${Python3_EXECUTABLE}|||${CMAKE_CURRENT_SOURCE_DIR}/typed.py"
             "|||--server.port=7000")
    add_test(
      NAME example.ai.typed_python
      COMMAND
        ${CMAKE_COMMAND} -DEXE=${CMAKE_COMMAND} "-DARGS=${python_args}"
        -DDIR=${CMAKE_CURRENT_BINARY_DIR}/python-run
        -DEXPECT_FILE=${CMAKE_CURRENT_SOURCE_DIR}/typed.expected -P
        ${PROJECT_SOURCE_DIR}/examples/exact.cmake)
  endif()
endif()
