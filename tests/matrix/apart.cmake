# The programs against an installed library and nothing else of this tree (D-345):
# the SDK is installed without a program, tools/ is copied where no lib/ is beside
# it, configured with the install's prefix, built, and each program run once.
cmake_minimum_required(VERSION 3.10)
file(REMOVE_RECURSE "${WORK}")
set(said "")

function(ran what)
  execute_process(
    COMMAND ${ARGN}
    OUTPUT_VARIABLE text
    ERROR_VARIABLE text
    RESULT_VARIABLE result)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "apart: ${what}: ${result}\n${text}")
  endif()
  set(said
      "${text}"
      PARENT_SCOPE)
endfunction()

set(build_type "")
if(CONFIG)
  set(build_type --config "${CONFIG}")
endif()
ran("configuring the SDK"
    "${CMAKE_COMMAND}"
    -S
    "${SRC}"
    -B
    "${WORK}/sdk"
    "-DCMAKE_INSTALL_PREFIX=${WORK}/prefix"
    -DCF_TOOLS=none
    -DCF_BUILD_DOCTOR=ON
    -DCF_BUILD_TESTING=OFF
    ${OPTIONS})
ran("building the SDK" "${CMAKE_COMMAND}" --build "${WORK}/sdk" ${build_type} -j4)
ran("installing the SDK" "${CMAKE_COMMAND}" --build "${WORK}/sdk" ${build_type}
    --target install)

file(COPY "${SRC}/tools" DESTINATION "${WORK}/alone")
ran("configuring the programs"
    "${CMAKE_COMMAND}"
    -S
    "${WORK}/alone/tools"
    -B
    "${WORK}/programs"
    "-DCMAKE_PREFIX_PATH=${WORK}/prefix"
    -DCF_TOOLS=codec,diff,doctor,gen)
ran("building the programs" "${CMAKE_COMMAND}" --build "${WORK}/programs"
    ${build_type} -j4)

set(bin "${WORK}/programs/tools/bin")
if(CONFIG AND EXISTS "${bin}/${CONFIG}")
  set(bin "${bin}/${CONFIG}")
endif()
file(WRITE "${WORK}/a.json" "{\"port\": 8080}\n")
file(WRITE "${WORK}/b.json" "{\"port\": 8081}\n")
# Windows looks for a DLL beside the program and along the path, and knows of no prefix.
if(CMAKE_HOST_WIN32)
  set(ENV{PATH} "${WORK}/prefix/bin;$ENV{PATH}")
endif()
foreach(tool codec doctor gen)
  ran("${tool} --version" "${bin}/configforge-${tool}" --version)
endforeach()
ran("diff" "${bin}/configforge-diff" "${WORK}/a.json" "${WORK}/a.json")
ran("codec" "${bin}/configforge-codec" convert "${WORK}/a.json" --to yaml)
if(NOT said MATCHES "port: 8080")
  message(FATAL_ERROR "apart: codec: ${said}")
endif()
ran("gen" "${bin}/configforge-gen" schema --from "${WORK}/a.json" --out
    "${WORK}/a.schema.json")
ran("gen check" "${bin}/configforge-gen" check --schema "${WORK}/a.schema.json"
    "${WORK}/b.json")
if(NOT said MATCHES "ok: 1 file")
  message(FATAL_ERROR "apart: gen check: ${said}")
endif()
