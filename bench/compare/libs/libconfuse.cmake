# libConfuse: its two sources, the scanner made by flex as its own build does
# (its git tree has no lexer.c), and what its configure finds on a system with
# glibc given here (D-281).
find_program(CFB_FLEX_EXE NAMES flex)
if(NOT CFB_FLEX_EXE)
  message(FATAL_ERROR "bench/compare: libconfuse needs flex")
endif()
set(confuse_lexer "${CMAKE_BINARY_DIR}/libconfuse/lexer.c")
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/libconfuse")
execute_process(
  COMMAND "${CFB_FLEX_EXE}" -Pcfg_yy "-o${confuse_lexer}"
          "${LIB_DIR}/src/lexer.l"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE out)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "bench/compare: libconfuse: flex: ${out}")
endif()
cfb_library(
  libconfuse
  SOURCES
  "${LIB_DIR}/src/confuse.c"
  "${confuse_lexer}"
  INCLUDES
  "${LIB_DIR}/src"
  DEFINITIONS
  _GNU_SOURCE
  "PACKAGE_VERSION=\"3.4\""
  "PACKAGE_STRING=\"libConfuse 3.4\""
  HAVE_FMEMOPEN
  HAVE_REALLOCARRAY
  HAVE_SETENV
  HAVE_STRCASECMP
  HAVE_STRDUP
  HAVE_STRINGS_H
  HAVE_STRING_H
  HAVE_STRNDUP
  HAVE_SYS_STAT_H
  HAVE_UNISTD_H
  HAVE_UNSETENV)
