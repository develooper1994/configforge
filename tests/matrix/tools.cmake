# The programs are apart from the library (D-344): CF_TOOLS builds those that
# it names and no other, and the tests of a build with one program configure.
# With -DPARENT=ON the other half: a project that takes ConfigForge in with
# add_subdirectory gets the library alone, and a program of it builds.
cmake_minimum_required(VERSION 3.10)

function(configured name source says)
  set(dir "${WORK}/${name}")
  file(REMOVE_RECURSE "${dir}")
  execute_process(
    COMMAND "${CMAKE_COMMAND}" -S "${source}" -B "${dir}" ${ARGN}
    OUTPUT_VARIABLE text
    ERROR_VARIABLE text
    RESULT_VARIABLE result)
  string(REGEX REPLACE "[ \n]+" " " text "${text}")
  if(says MATCHES "^CF_TOOLS")
    if(result EQUAL 0)
      message(FATAL_ERROR "tools: ${name}: not refused")
    endif()
  elseif(NOT result EQUAL 0)
    message(FATAL_ERROR "tools: ${name}: ${text}")
  endif()
  string(FIND "${text}" "${says}" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "tools: ${name}: without '${says}': ${text}")
  endif()
endfunction()

if(NOT PARENT)
  foreach(tool codec diff doctor gen)
    configured(${tool} "${SRC}" "-- tools: ${tool} --" -DCF_TOOLS=${tool})
  endforeach()
  configured(two "${SRC}" "-- tools: codec diff --" -DCF_TOOLS=diff,Codec)
  configured(none "${SRC}" "-- tools: none --" -DCF_TOOLS=none)
  # Doctor's rules are the SDK's (D-345): there without a program, and never
  # missing behind one that was asked for.
  configured(rules "${SRC}" "-- tools: none --" -DCF_TOOLS=none
             -DCF_BUILD_DOCTOR=ON -DCF_BUILD_TESTING=OFF)
  if(NOT EXISTS "${WORK}/rules/doctor")
    message(FATAL_ERROR "tools: CF_BUILD_DOCTOR=ON has no library")
  endif()
  configured(ruleless "${SRC}" "CF_TOOLS: gen needs" -DCF_TOOLS=gen
             -DCF_BUILD_DOCTOR=OFF)
  configured(unknown "${SRC}" "CF_TOOLS: 'docter' is no program"
             -DCF_TOOLS=docter)
  configured(alone "${SRC}" "CF_TOOLS: 'none' stands alone"
             -DCF_TOOLS=none,codec)
  configured(
    needs
    "${SRC}"
    "CF_TOOLS: doctor needs"
    -DCF_TOOLS=doctor
    -DCF_WITH_REPORT=OFF)
  return()
endif()

# In another project: the library, and the programs only when they are asked for.
set(parent "${WORK}/parent")
file(
  WRITE "${parent}/CMakeLists.txt"
  "cmake_minimum_required(VERSION 3.10)\nproject(parent C CXX)\n"
  "add_subdirectory(\"${SRC}\" configforge)\n"
  "if(TARGET configforge_codec)\n  message(STATUS \"parent: has codec\")\n"
  "else()\n  message(STATUS \"parent: the library alone\")\nendif()\n"
  "add_executable(app app.c)\n"
  "target_link_libraries(app PRIVATE ConfigForge::configforge)\n"
  "install(TARGETS app DESTINATION bin)\n")
file(WRITE "${parent}/app.c"
     "#include <configforge/configforge.h>\n#include <stdio.h>\n"
     "int main(void) { puts(cf_version()); return 0; }\n")
configured(taken-in-asked "${parent}" "parent: has codec" -DCF_TOOLS=codec)
configured(taken-in "${parent}" "parent: the library alone" -DCF_FORMATS=json)
execute_process(
  COMMAND "${CMAKE_COMMAND}" --build "${WORK}/taken-in" --config Release
          --target app
  OUTPUT_VARIABLE text
  ERROR_VARIABLE text
  RESULT_VARIABLE result)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "tools: a project with the library in it: ${text}")
endif()
