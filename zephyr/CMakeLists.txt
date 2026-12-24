# Copyright (C) 2026 Mustafa Selcuk Caglar
# SPDX-License-Identifier: Zlib
#
# The library as one file, made in the build directory from this checkout
# (scripts/release/packaging.py device); the formats are Kconfig's.
if(CONFIG_CONFIGFORGE)
  set(configforge_dir ${CMAKE_CURRENT_BINARY_DIR}/configforge)
  execute_process(
    COMMAND
      ${PYTHON_EXECUTABLE}
      ${CMAKE_CURRENT_LIST_DIR}/../scripts/release/packaging.py device
      ${configforge_dir}
    RESULT_VARIABLE rc
    ERROR_VARIABLE err)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "configforge: its sources were not made: ${err}")
  endif()

  zephyr_include_directories(${configforge_dir})
  foreach(
    format
    JSON
    CBOR
    INI
    TOML
    YAML
    MSGPACK
    REAL)
    if(CONFIG_CONFIGFORGE_${format})
      zephyr_compile_definitions(CF_WITH_${format}=1)
    else()
      zephyr_compile_definitions(CF_WITH_${format}=0)
    endif()
  endforeach()
  zephyr_library()
  zephyr_library_sources(${configforge_dir}/configforge.c)
endif()
