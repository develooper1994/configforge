# CF_WITH_TEXT_FORMATS and CF_WITH_BINARY_FORMATS (D-150): a family that is
# OFF leaves out every format it holds, also one asked for by name; the other
# family and JSON stay. Read from the options header each build compiles with,
# and the serialization library is built, so each half links nothing of the
# other.
cmake_minimum_required(VERSION 3.10)

function(family name off on)
  set(dir "${WORK}/${name}")
  file(REMOVE_RECURSE "${dir}")
  execute_process(
    COMMAND
      "${CMAKE_COMMAND}" -S "${SRC}" -B "${dir}" "-UCF_*"
      -DCMAKE_BUILD_TYPE=MinSizeRel -DCF_BUILD_TESTING=OFF
      -DCF_BUILD_EXAMPLES=OFF -DCF_BUILD_TOOLS=OFF -DCF_ENABLE_GATES=OFF
      ${ARGN}
    RESULT_VARIABLE result
    OUTPUT_QUIET)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "families: ${name} does not configure")
  endif()
  file(GLOB_RECURSE header "${dir}/cf_build_options.h")
  if(NOT header)
    message(FATAL_ERROR "families: ${name} has no cf_build_options.h")
  endif()
  list(GET header 0 header)
  file(READ "${header}" text)
  foreach(value 0 1)
    set(formats ${off})
    if(value)
      set(formats ${on})
    endif()
    foreach(format ${formats})
      if(NOT text MATCHES "#define CF_WITH_${format} +${value}")
        message(FATAL_ERROR "families: ${name}: CF_WITH_${format} is not ${value}")
      endif()
    endforeach()
  endforeach()
  execute_process(
    COMMAND "${CMAKE_COMMAND}" --build "${dir}" --target configforge_serialize
    RESULT_VARIABLE result
    OUTPUT_QUIET)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "families: ${name} does not build")
  endif()
endfunction()

set(text INI TOML YAML XML HTML PROPERTIES CSV JSONL HCL HOCON KDL)
set(binary CBOR MSGPACK BSON UBJSON SMILE ION BENCODE AVRO PROTOBUF THRIFT FLATBUFFERS CAPNP PLIST TLV)
family(binary-only "${text}" "JSON;${binary}" -DCF_WITH_TEXT_FORMATS=OFF
       -DCF_WITH_TOML=ON -DCF_WITH_XML=ON)
family(text-only "${binary}" "JSON;INI;TOML;YAML;XML;HTML;PROPERTIES;CSV;JSONL;HCL;HOCON;KDL"
       -DCF_WITH_BINARY_FORMATS=OFF -DCF_WITH_CBOR=ON)
family(one-format "${binary};INI;YAML;PROPERTIES;CSV;JSONL;XML;HTML;HCL;HOCON;KDL" "JSON;TOML"
       -DCF_WITH_BINARY_FORMATS=OFF -DCF_WITH_INI=OFF -DCF_WITH_YAML=OFF
       -DCF_WITH_PROPERTIES=OFF -DCF_WITH_CSV=OFF -DCF_WITH_JSONL=OFF -DCF_WITH_XML=OFF -DCF_WITH_HTML=OFF -DCF_WITH_HCL=OFF -DCF_WITH_HOCON=OFF -DCF_WITH_KDL=OFF)
