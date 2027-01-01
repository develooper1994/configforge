# Each source is a part that a build can leave out (D-343): the library is
# built without -DSOURCE, and sources.c asks for it and begins a program.
cmake_minimum_required(VERSION 3.10)

function(without source)
  set(dir "${WORK}/${source}")
  file(REMOVE_RECURSE "${dir}")
  execute_process(
    COMMAND
      "${CMAKE_COMMAND}" -S "${SRC}" -B "${dir}" "-UCF_*" -DCF_BUILD_TESTING=OFF
      -DCF_BUILD_EXAMPLES=OFF -DCF_BUILD_TOOLS=OFF -DCF_ENABLE_GATES=OFF
      -DCF_FORMATS=json "-DCF_WITH_${source}=OFF"
      "-DCMAKE_INSTALL_PREFIX=${dir}/installed"
    RESULT_VARIABLE result
    OUTPUT_QUIET)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "sources: without ${source}: it does not configure")
  endif()
  execute_process(
    COMMAND "${CMAKE_COMMAND}" --build "${dir}" --target install --config
            Release --parallel 2
    RESULT_VARIABLE result
    OUTPUT_QUIET)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "sources: without ${source}: it does not build")
  endif()
  # A project of its own, which takes the library as an installed program does.
  file(
    WRITE "${dir}/probe/CMakeLists.txt"
    "cmake_minimum_required(VERSION 3.10)\nproject(probe C)\n"
    "find_package(ConfigForge CONFIG REQUIRED)\n"
    "add_executable(probe \"${SRC}/tests/matrix/sources.c\")\n"
    "target_compile_definitions(probe PRIVATE WITHOUT=${source})\n"
    "target_link_libraries(probe PRIVATE ConfigForge::configforge)\n"
    "set_target_properties(probe PROPERTIES RUNTIME_OUTPUT_DIRECTORY \"${dir}/probe/$<1:bin>\")\n"
  )
  foreach(step "-S;${dir}/probe;-B;${dir}/probe/build;-DCMAKE_PREFIX_PATH=${dir}/installed"
               "--build;${dir}/probe/build;--config;Release")
    execute_process(
      COMMAND "${CMAKE_COMMAND}" ${step}
      RESULT_VARIABLE result
      OUTPUT_VARIABLE out
      ERROR_VARIABLE out)
    if(NOT result EQUAL 0)
      message(FATAL_ERROR "sources: without ${source}: the probe: ${out}")
    endif()
  endforeach()
  execute_process(
    COMMAND "${dir}/probe/bin/probe"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE out)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "sources: without ${source}:\n${out}")
  endif()
endfunction()

without(${SOURCE})
