# libucl: the C sources its own CMakeLists.txt compiles, without a config.h,
# which ucl_internal.h then does without; no Lua, no signatures, no URL (D-281).
cfb_library(
  libucl
  SOURCES
  "${LIB_DIR}/src/ucl_emitter.c"
  "${LIB_DIR}/src/ucl_emitter_streamline.c"
  "${LIB_DIR}/src/ucl_emitter_utils.c"
  "${LIB_DIR}/src/ucl_hash.c"
  "${LIB_DIR}/src/ucl_cbor.c"
  "${LIB_DIR}/src/ucl_msgpack.c"
  "${LIB_DIR}/src/ucl_parser.c"
  "${LIB_DIR}/src/ucl_schema.c"
  "${LIB_DIR}/src/ucl_sexp.c"
  "${LIB_DIR}/src/ucl_util.c"
  INCLUDES
  "${LIB_DIR}/include"
  "${LIB_DIR}/src"
  "${LIB_DIR}/uthash"
  "${LIB_DIR}/klib")
