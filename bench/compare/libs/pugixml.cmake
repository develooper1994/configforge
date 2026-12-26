# pugixml: src/pugixml.cpp with its pugiconfig.hpp as shipped; no definition.
cfb_library(
  pugixml
  SOURCES
  "${LIB_DIR}/src/pugixml.cpp"
  INCLUDES
  "${LIB_DIR}/src"
  CXX)
cfb_adapter(
  pugixml
  adapters/pugixml.cpp
  VERSIONOF
  pugixml
  LIBS
  pugixml)
