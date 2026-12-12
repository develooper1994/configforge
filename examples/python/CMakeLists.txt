# The Python examples: the C ones through bindings/python, run with the
# shared library this build made and checked for the same lines as their
# C and Rust twins.
find_package(
  Python3
  COMPONENTS Interpreter
  QUIET)
if(NOT Python3_Interpreter_FOUND)
  message(STATUS "examples: no Python 3; the Python examples are not run")
  return()
endif()

# Register a run of one Python example.
#
# ~~~
# python_expect(<example> <working-dir> <regex>...)
# ~~~
function(python_expect name dir)
  string(REPLACE ";" "|||" wanted "${ARGN}")
  set(src ${CMAKE_SOURCE_DIR}/bindings/python/src)
  set(args
      "-E|||env|||CONFIGFORGE_LIB=$<TARGET_FILE:configforge>"
      "|||PYTHONPATH=${src}|||${Python3_EXECUTABLE}"
      "|||${CMAKE_CURRENT_SOURCE_DIR}/${name}.py")
  string(REPLACE ";" "" args "${args}")
  add_test(NAME example.${name}_python
           COMMAND ${CMAKE_COMMAND} -DEXE=${CMAKE_COMMAND} "-DARGS=${args}"
                   -DDIR=${dir} "-DEXPECT=${wanted}" -P ${CF_EXAMPLE_EXPECT})
endfunction()

file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/tier0-run)
python_expect(tier0 ${CMAKE_CURRENT_BINARY_DIR}/tier0-run "tls=off")

# docs/start/python.md's program (G-6, D-160): run as the page runs it,
# with --server.port=7000, held to every line of start.expected.
file(STRINGS ${CMAKE_CURRENT_SOURCE_DIR}/start.expected start_lines)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
                                    ${CMAKE_CURRENT_SOURCE_DIR}/start.expected)
set(start_expect "")
foreach(line ${start_lines})
  string(REGEX REPLACE "([][+.*()^$?|\\{}])" "\\\\\\1" line "${line}")
  list(APPEND start_expect "${line}")
endforeach()
string(REPLACE ";" "|||" start_expect "${start_expect}")
set(start_args
    "-E|||env|||CONFIGFORGE_LIB=$<TARGET_FILE:configforge>"
    "|||PYTHONPATH=${CMAKE_SOURCE_DIR}/bindings/python/src"
    "|||${Python3_EXECUTABLE}|||${CMAKE_CURRENT_SOURCE_DIR}/start.py"
    "|||--server.port=7000")
string(REPLACE ";" "" start_args "${start_args}")
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/start-run)
add_test(
  NAME example.start_python
  COMMAND
    ${CMAKE_COMMAND} -DEXE=${CMAKE_COMMAND} "-DARGS=${start_args}"
    -DDIR=${CMAKE_CURRENT_BINARY_DIR}/start-run "-DEXPECT=${start_expect}" -P
    ${CF_EXAMPLE_EXPECT})
if(CF_WITH_TOML
   AND CF_WITH_DIR
   AND CF_WITH_DOTENV)
  python_expect(
    layers
    ${CMAKE_SOURCE_DIR}/examples/c/layers
    "server.host = \"0.0.0.0\""
    "server.port = 9443"
    "server.workers = 12"
    "conf.d +12 +selected +conf.d/90-local.ini"
    "db.url = <sensitive"
    "log.level = \"warn\""
    "cache.size = 64")
endif()
