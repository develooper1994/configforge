# mpack: the reader and the writer and what they need, with its defaults; the typed reads
# (mpack-expect) make the list that the writer is timed over, and the tree is not built.
cfb_library(
  mpack
  SOURCES
  "${LIB_DIR}/src/mpack/mpack-platform.c"
  "${LIB_DIR}/src/mpack/mpack-common.c"
  "${LIB_DIR}/src/mpack/mpack-reader.c"
  "${LIB_DIR}/src/mpack/mpack-writer.c"
  "${LIB_DIR}/src/mpack/mpack-expect.c"
  INCLUDES
  "${LIB_DIR}/src/mpack")
cfb_adapter(
  mpack
  adapters/mpack.cpp
  VERSIONOF
  mpack
  LIBS
  mpack)
