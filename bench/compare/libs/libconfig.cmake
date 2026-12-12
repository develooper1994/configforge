# libconfig: the C library's sources as its git tree has them (grammar.c and
# scanner.c are generated and committed there). wincompat.c is Windows's and
# left out. LIBCONFIG_STATIC: no dllimport. Only the C API is used; the C++
# part (libconfig.c++) is not built (L-15b).
cfb_library(
  libconfig
  SOURCES
  "${LIB_DIR}/lib/grammar.c"
  "${LIB_DIR}/lib/scanner.c"
  "${LIB_DIR}/lib/libconfig.c"
  "${LIB_DIR}/lib/scanctx.c"
  "${LIB_DIR}/lib/strbuf.c"
  "${LIB_DIR}/lib/strvec.c"
  "${LIB_DIR}/lib/util.c"
  INCLUDES
  "${LIB_DIR}/lib"
  DEFINITIONS
  LIBCONFIG_STATIC)
cfb_adapter(
  libconfig
  adapters/libconfig.cpp
  VERSIONOF
  libconfig
  LIBS
  libconfig)
