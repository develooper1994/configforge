if(TARGET configforge_jq)
  set(scenarios "")
  if(CF_WITH_YAML)
    list(APPEND scenarios yaml)
    if(CF_WITH_JSON)
      list(
        APPEND
        scenarios
        literal
        wide-literal
        compile-error
        runtime-error
        atomic-error
        multiple
        deep
        slow-reader
        time-limit
        memory-limit)
    endif()
  endif()
  if(CF_WITH_TOML)
    list(APPEND scenarios toml)
  endif()
  foreach(scenario IN LISTS scenarios)
    add_test(
      NAME jq.${scenario}
      COMMAND
        ${CMAKE_COMMAND} -DFRONT=$<TARGET_FILE:configforge_front>
        -DSCENARIO=${scenario} -P ${CMAKE_CURRENT_SOURCE_DIR}/command.cmake)
    set_tests_properties(jq.${scenario} PROPERTIES TIMEOUT 20)
  endforeach()
else()
  add_test(
    NAME jq.disabled
    COMMAND ${CMAKE_COMMAND} -DFRONT=$<TARGET_FILE:configforge_front>
            -DSCENARIO=disabled -P ${CMAKE_CURRENT_SOURCE_DIR}/command.cmake)
endif()
