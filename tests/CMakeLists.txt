# The unit tests are in lib/<component>/tests (D-100); the tests here cross
# components. clang-tidy is pointed at the product - the library and Doctor
# - and not at the programs that exercise it. Here its findings were a printf
# whose result went unchecked and a test asserting on a pointer it had just
# checked, forty of them, and a check whose advice nobody will take
# teaches people to run it with the output ignored. The tests still get
# the compiler's warnings, cppcheck, -fanalyzer and the sanitisers.
add_definitions(-DCF_INTERNAL_API=1)
set(CMAKE_C_CLANG_TIDY "")

# A build with no C library has one test, the freestanding program: the
# unit tests use stdio and malloc, and would fail by design (K-11b).
if(CF_NO_STDIO OR CF_NO_STDLIB)
  add_subdirectory(platform)
  return()
endif()

# Registered first, in the order a component uses another, as the unit tests
# always were.
foreach(
  c
  lanes
  port
  numeric
  base
  platform
  text
  serialize
  baked
  config
  cxx)
  add_subdirectory(${CMAKE_SOURCE_DIR}/lib/${c}/tests
                   ${CMAKE_BINARY_DIR}/lib/${c}/tests)
endforeach()
if(CF_WITH_COMPRESS)
  add_subdirectory(${CMAKE_SOURCE_DIR}/lib/compress/tests
                   ${CMAKE_BINARY_DIR}/lib/compress/tests)
endif()
add_subdirectory(profile)
add_subdirectory(misra)
add_subdirectory(matrix)
add_subdirectory(release)
add_subdirectory(work)
add_subdirectory(check)
add_subdirectory(conformance)
set(CF_TEST_PROPERTIES_JAVA
    ${CF_TEST_PROPERTIES_JAVA}
    PARENT_SCOPE)

if(TARGET doctor OR TARGET configforge_gen)
  add_subdirectory(doctor)
endif()
if(TARGET configforge_gen)
  add_subdirectory(gen)
endif()

# The Guide's front ends (examples/frontends/): each tool that is on the PATH
# exports its example and `gen build` takes it from there.
if(CF_WITH_EMIT
   AND CF_WITH_TOML
   AND TARGET configforge_gen)
  foreach(
    tool
    cue
    pkl
    jsonnet
    dhall-to-json
    nickel
    kcl)
    add_test(
      NAME frontends.${tool}
      COMMAND
        ${CMAKE_COMMAND} -DTOOL=${tool} -DGEN=$<TARGET_FILE:configforge_gen>
        "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/frontends/${tool}" -P
        "${CMAKE_SOURCE_DIR}/examples/frontends/check.cmake")
    set_tests_properties(
      frontends.${tool} PROPERTIES SKIP_REGULAR_EXPRESSION
                                   "skipped: ${tool} not found" TIMEOUT 120)
  endforeach()
endif()

# The serialization library's program: it needs neither the report nor
# the JSON option.
if(CF_BUILD_TOOLS AND TARGET configforge_codec)
  add_subdirectory(codec)
endif()
if(CF_BUILD_TOOLS AND TARGET configforge_query)
  add_subdirectory(query)
endif()
if(TARGET configforge_front)
  add_subdirectory(jq)
endif()

# Every program with paths beyond a code page, on its command line.
if(CF_BUILD_TOOLS AND CF_WITH_JSON)
  set(utf8_programs "")
  foreach(
    program
    codec
    diff
    gen
    query
    front)
    if(TARGET configforge_${program})
      string(TOUPPER ${program} upper)
      list(APPEND utf8_programs
           "-D${upper}=$<TARGET_FILE:configforge_${program}>")
    endif()
  endforeach()
  if(TARGET doctor)
    list(APPEND utf8_programs "-DDOCTOR=$<TARGET_FILE:doctor>")
  endif()
  if(utf8_programs)
    add_test(
      NAME tools.utf8
      COMMAND
        ${CMAKE_COMMAND} ${utf8_programs} -DEMIT=${CF_WITH_EMIT}
        "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/tools_utf8" -P
        "${CMAKE_CURRENT_SOURCE_DIR}/tools/utf8.cmake")
  endif()
endif()

# The front door, `configforge <command>`, and the programs it runs.
if(CF_BUILD_TOOLS AND TARGET configforge_front)
  add_subdirectory(front)
endif()

if(CF_FUZZ)
  add_subdirectory(fuzz)
endif()

# The Python binding loads the library with ctypes, which needs a shared
# build: run where there is one (verify's EXTRA=shared, CI's shared job)
# and a Python 3 to run it.
if(BUILD_SHARED_LIBS AND CF_WITH_INI)
  find_package(
    Python3
    COMPONENTS Interpreter
    QUIET)
  if(Python3_Interpreter_FOUND)
    file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/python)
    add_test(
      NAME python.binding
      COMMAND
        ${CMAKE_COMMAND} -E env CONFIGFORGE_LIB=$<TARGET_FILE:configforge>
        ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/python/test_binding.py
        ${CMAKE_SOURCE_DIR}/bindings/python/src
        ${CMAKE_CURRENT_BINARY_DIR}/python)
  endif()
endif()

# The .NET binding loads the library by P/Invoke, which needs a shared build
# as Python's does.
if(BUILD_SHARED_LIBS)
  add_subdirectory(${CMAKE_SOURCE_DIR}/bindings/dotnet
                   ${CMAKE_CURRENT_BINARY_DIR}/dotnet)
endif()

# The Go binding compiles the amalgamation itself (D-171), so it needs no
# shared build; asked for with CF_GO, as Rust is with CF_RUST.
if(CF_GO)
  add_subdirectory(${CMAKE_SOURCE_DIR}/bindings/go
                   ${CMAKE_CURRENT_BINARY_DIR}/go)
endif()
