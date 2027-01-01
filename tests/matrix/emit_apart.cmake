# The writers are files of their own (D-150): a build with cf_emit holds a
# `<fmt>_emit.c.o` member of the serialization library for each of the six
# formats that write, and a read-only build holds none.
cmake_minimum_required(VERSION 3.10)

find_program(ar_program NAMES ar)
if(NOT ar_program)
  message(STATUS "emit_apart: GNU ar is required; not checked")
  return()
endif()
if(NOT DEFINED WORK)
  set(WORK "${CMAKE_CURRENT_LIST_DIR}/../../build-emit-apart")
endif()
get_filename_component(WORK "${WORK}" ABSOLUTE)
file(REMOVE_RECURSE "${WORK}")

function(emit_members emit out)
  set(dir "${WORK}/emit-${emit}")
  execute_process(
    COMMAND
      "${CMAKE_COMMAND}" -S "${SRC}" -B "${dir}" "-UCF_*"
      -DCMAKE_BUILD_TYPE=MinSizeRel -DCF_BUILD_TESTING=OFF
      -DCF_BUILD_EXAMPLES=OFF -DCF_BUILD_TOOLS=OFF -DCF_ENABLE_GATES=OFF
      "-DCF_WITH_EMIT=${emit}"
    RESULT_VARIABLE result
    OUTPUT_QUIET)
  if(result EQUAL 0)
    execute_process(
      COMMAND "${CMAKE_COMMAND}" --build "${dir}" --target
              configforge_serialize
      RESULT_VARIABLE result
      OUTPUT_QUIET)
  endif()
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "emit_apart: could not build with CF_WITH_EMIT=${emit}")
  endif()
  # Visual Studio's generator writes its own .lib, which ar does not list.
  file(GLOB_RECURSE other "${dir}/configforge_serialize.lib")
  if(other)
    set(${out}
        "not GNU"
        PARENT_SCOPE)
    return()
  endif()
  execute_process(
    COMMAND "${ar_program}" t "${dir}/libconfigforge_serialize.a"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE members)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "emit_apart: cannot list the library for ${emit}")
  endif()
  string(REGEX MATCHALL "[a-z_]+_emit[.]c[.]o" found "${members}")
  list(SORT found)
  set(${out}
      "${found}"
      PARENT_SCOPE)
endfunction()

emit_members(ON with)
if("${with}" STREQUAL "not GNU")
  message(STATUS "emit_apart: GNU ar is required; not checked")
  file(REMOVE_RECURSE "${WORK}")
  return()
endif()
set(want avro_emit.c.o bencode_emit.c.o bplist_emit.c.o braces_emit.c.o bson_emit.c.o capnp_emit.c.o cbor_emit.c.o csv_emit.c.o flatbuffers_emit.c.o ini_emit.c.o ion_emit.c.o json_emit.c.o kdl_emit.c.o msgpack_emit.c.o plist_xml_emit.c.o properties_emit.c.o protobuf_emit.c.o smile_emit.c.o thrift_emit.c.o toml_emit.c.o tree_emit.c.o ubjson_emit.c.o xml_emit.c.o yaml_emit.c.o)
if(NOT "${with}" STREQUAL "${want}")
  message(FATAL_ERROR "emit_apart: with cf_emit the library holds "
                      "'${with}', not '${want}'")
endif()
emit_members(OFF without)
if(NOT "${without}" STREQUAL "")
  message(FATAL_ERROR "emit_apart: a read-only build links '${without}'")
endif()
file(REMOVE_RECURSE "${WORK}")
