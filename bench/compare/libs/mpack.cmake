# mpack: the reader and what it needs, with its defaults; the tree (mpack-node), the
# typed reads (mpack-expect) and the writer are not the read path that is measured.
cfb_library(
  mpack
  SOURCES
  "${LIB_DIR}/src/mpack/mpack-platform.c"
  "${LIB_DIR}/src/mpack/mpack-common.c"
  "${LIB_DIR}/src/mpack/mpack-reader.c"
  INCLUDES
  "${LIB_DIR}/src/mpack")
cfb_adapter(
  mpack
  adapters/mpack.cpp
  VERSIONOF
  mpack
  LIBS
  mpack)
