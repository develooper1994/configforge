# configforge-codec: the serialization library's own program. It reads
# documents and never a configuration, so it is linked to
# configforge_serialize alone and is compiled without the internal API tier
# (D-51, D-88; Doctor's and gen's directories define it, this one does
# not): it is the proof that the serialization library is enough. edit.c alone,
# and what reads a number (embed.c, train.c, value_arg.c and gzip.c), are
# compiled with that tier, for the editor's engine and the reading of numbers,
# which the same library holds (F-3i).
add_executable(
  configforge_codec
  codec.c
  combine.c
  convert.c
  convert_core.c
  detect.c
  dump.c
  edit.c
  edit_out.c
  edit_tree.c
  embed.c
  formats.c
  pairs.c
  patch.c
  recode.c
  repair.c
  tidy.c
  schema.c
  split.c
  sql_out.c
  sql_records.c
  value_arg.c
  ../args.c
  ../jobs.c
  ../node_path.c
  ../out_file.c)
set_source_files_properties(
  edit.c embed.c train.c value_arg.c ../node_path.c
  ${CMAKE_CURRENT_LIST_DIR}/../../lib/compress/src/gzip.c
  PROPERTIES COMPILE_DEFINITIONS CF_INTERNAL_API=1)
# Compressed input (Y-19). The serialization library knows no compression, so
# the program carries lib/compress itself, in a static library of its own: its
# functions are then no imports of a DLL (CF_LINKS_STATIC).
set(codec_compress ${CMAKE_CURRENT_LIST_DIR}/../../lib/compress)
add_library(configforge_codec_packed STATIC packed.c train.c)
target_link_libraries(configforge_codec_packed PUBLIC configforge_serialize)
target_compile_definitions(configforge_codec_packed PRIVATE CF_LINKS_STATIC=1)
target_include_directories(configforge_codec_packed
                           PRIVATE ${codec_compress}/include)
if(CF_WITH_COMPRESS)
  target_sources(
    configforge_codec_packed
    PRIVATE ${codec_compress}/src/compress.c ${codec_compress}/src/stream.c
            ${codec_compress}/src/gzip.c ${codec_compress}/src/inflate.c
            ${codec_compress}/src/zstd.c
            ${codec_compress}/src/xz.c ${codec_compress}/src/lz4.c)
  foreach(method ZLIB ZSTD LZMA LZ4)
    if(CF_WITH_${method})
      target_include_directories(configforge_codec_packed
                                 PRIVATE ${CF_${method}_INCLUDE_DIR})
      target_link_libraries(configforge_codec_packed
                            PRIVATE ${CF_${method}_LIBRARY})
    endif()
  endforeach()
endif()
set_target_properties(
  configforge_codec_packed
  PROPERTIES C_STANDARD 90
             C_STANDARD_REQUIRED ON
             C_EXTENSIONS OFF)
configforge_apply_warnings(configforge_codec_packed)
configforge_apply_hardening(configforge_codec_packed)
configforge_apply_analysis(configforge_codec_packed)
target_link_libraries(configforge_codec PRIVATE configforge_codec_packed
                                                configforge_serialize)
# codec check --jobs: threads of the program's own (Q-11). CF_SINGLE_THREADED is the
# library's promise about itself, and takes them out too.
if(NOT CF_SINGLE_THREADED)
  if(WIN32)
    target_compile_definitions(configforge_codec PRIVATE CF_TOOL_WIN32_THREADS=1)
  else()
    find_package(Threads QUIET)
    if(CMAKE_USE_PTHREADS_INIT)
      target_compile_definitions(configforge_codec PRIVATE CF_TOOL_PTHREADS=1)
      target_link_libraries(configforge_codec PRIVATE Threads::Threads)
    endif()
  endif()
endif()
if(MINGW)
  target_link_libraries(configforge_codec PRIVATE -municode) # args.c has wmain
endif()
target_include_directories(
  configforge_codec PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../lib/text/src")
option(CF_CODEC_VALIDATION_ONLY_EXPERIMENT
       "Opt-in static codec check pilot: validate strict JSON without storing values" OFF)
if(CF_CODEC_VALIDATION_ONLY_EXPERIMENT)
  if(BUILD_SHARED_LIBS OR NOT CF_WITH_JSON)
    message(FATAL_ERROR "JSON validation-only pilot needs static libraries and JSON")
  endif()
  # Only the explicit experiment may use the uninstalled projection hook.
  target_include_directories(configforge_codec PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../../lib/serialize/src")
  target_compile_definitions(configforge_codec PRIVATE CF_CODEC_VALIDATION_ONLY_EXPERIMENT=1)
  target_compile_definitions(configforge_serialize PRIVATE CF_PROJECTION_PILOT=1)
endif()

set_target_properties(
  configforge_codec
  PROPERTIES C_STANDARD 90
             C_STANDARD_REQUIRED ON
             C_EXTENSIONS OFF
             OUTPUT_NAME configforge-codec
             RUNTIME_OUTPUT_DIRECTORY ${CF_TOOLS_DIR})
configforge_apply_warnings(configforge_codec)
configforge_apply_hardening(configforge_codec)
configforge_apply_analysis(configforge_codec)

# In a Windows shared build the tests' programs stay in bin/ beside the
# DLL; a tool that links the library gets it copied beside it.
if(WIN32 AND BUILD_SHARED_LIBS)
  add_custom_command(
    TARGET configforge_codec
    POST_BUILD
    COMMAND
      ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:configforge_serialize>
      $<TARGET_FILE_DIR:configforge_codec>
    VERBATIM)
endif()
# An installed shared build finds the library by its run path.
if(BUILD_SHARED_LIBS AND NOT WIN32)
  if(APPLE)
    set(codec_rpath "@loader_path/../${CMAKE_INSTALL_LIBDIR}")
  else()
    set(codec_rpath "$ORIGIN/../${CMAKE_INSTALL_LIBDIR}")
  endif()
  set_property(TARGET configforge_codec PROPERTY INSTALL_RPATH "${codec_rpath}")
endif()

# Everything clang-tidy checks, less cert-err33-c, as Doctor's.
if(CMAKE_C_CLANG_TIDY)
  set(codec_tidy ${CMAKE_C_CLANG_TIDY} --checks=-cert-err33-c)
  set_property(TARGET configforge_codec configforge_codec_packed
               PROPERTY C_CLANG_TIDY "${codec_tidy}")
endif()
