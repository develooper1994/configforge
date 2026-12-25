# Whole libraries (D-281): one small program - 24 settings with defaults, a file,
# the environment and the command line, checked, in one struct - written once
# for each configuration library, with the flags of the rest of the comparison.
# whole_<library> is built as ../size/ builds its programs, so that its file less
# whole_empty's is the code it adds. Read by scripts/bench/run.py.
set(CFB_WHOLE_LINES "")

# cfb_whole(<id> <its source> <file of settings> <library's target>...)
function(cfb_whole id source file)
  add_executable(whole_${id} whole.c whole_layers.c ${source})
  target_include_directories(whole_${id} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
  set_target_properties(whole_${id} PROPERTIES C_STANDARD 99)
  cfb_flags(whole_${id})
  target_compile_options(
    whole_${id}
    PRIVATE -Wall
            -Wextra
            -Werror
            -ffunction-sections
            -fdata-sections)
  target_link_options(whole_${id} PRIVATE -Wl,--gc-sections -Wl,-s)
  target_link_libraries(whole_${id} PRIVATE ${ARGN})
  if(file)
    set(CFB_WHOLE_LINES
        "${CFB_WHOLE_LINES}${id} ${file}\n"
        PARENT_SCOPE)
    # The same settings, printed as the same text, from every library; what one
    # refuses, all do.
    add_test(
      NAME whole.same.${id}
      COMMAND
        "${CMAKE_COMMAND}" "-DPROGRAM=$<TARGET_FILE:whole_${id}>"
        "-DFILE=${CMAKE_CURRENT_SOURCE_DIR}/${file}"
        "-DEXPECTED=${CMAKE_CURRENT_SOURCE_DIR}/whole.expected"
        "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/${id}" -P
        "${CMAKE_CURRENT_SOURCE_DIR}/check.cmake")
  endif()
endfunction()

cfb_whole(empty whole_empty.c "" m)
# libconfigforge.a is this tree's, built by ../CMakeLists.txt; what else a
# program of its links, expat, is the system's and is not in the count.
cfb_whole(configforge whole_configforge.c whole.toml cfb_config_core
          lib_configforge)
if(CF_BENCH_LIBS)
  cfb_whole(libconfig whole_libconfig.c whole.cfg sizelib_libconfig m)
  cfb_whole(libconfuse whole_libconfuse.c whole.confuse sizelib_libconfuse)
  # its paths are "server|port"
  target_compile_definitions(whole_libconfuse PRIVATE "WHOLE_DOT=\"|\"")
  cfb_whole(libucl whole_libucl.c whole.ucl sizelib_libucl m)

  # ConfigForge once more, as a program that looks at its size builds it: TOML
  # alone, and none of the parts that this one does not call.
  set(small "${CMAKE_BINARY_DIR}/configforge-toml")
  set(options -DCF_GC_SECTIONS=ON)
  foreach(
    part
    AVRO
    BENCODE
    BSON
    CAPNP
    CBOR
    COMPOSE
    COMPRESS
    DIR
    DOCEDIT
    DOM
    DOTENV
    EMIT
    FLATBUFFERS
    HCL
    HOCON
    IMAGE
    IMAGE_SHARE
    INCLUDE
    INI
    INSITU
    ION
    JSON
    KDL
    LAZY
    LIVE
    MEMBERS
    MSGPACK
    PATTERN
    PLIST
    PREFERENCES
    PROPERTIES
    PROTOBUF
    REPORT
    SCHEMA
    SMILE
    SQLITE
    STREAM
    THRIFT
    TLV
    UBJSON
    WRITEBACK
    XML
    YAML)
    list(APPEND options -DCF_WITH_${part}=OFF)
  endforeach()
  cfb_configforge("${small}" ${options})
  cfb_whole(
    configforge-toml
    whole_configforge.c
    whole.toml
    "${small}/libconfigforge.a"
    "${small}/libconfigforge_serialize.a"
    m)
  target_include_directories(whole_configforge-toml
                             PRIVATE "${small}/staged/include")
endif()

# What run.py measures: a program and its file of settings a line.
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/whole.txt" "${CFB_WHOLE_LINES}")
