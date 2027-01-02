# libFuzzer harnesses, one per reader of untrusted bytes (CF_FUZZ, clang).
#
# The fuzz.* tests run each for CF_FUZZ_SECONDS from test_fuzz.c's own
# corpora, which fuzz.seeds writes first, and keep what they learn in
# corpus_<reader>: every input that reached new code, which the next run
# starts from instead of learning it again (CI caches the directories
# and minimises them). A crash, a leak or a sanitiser report fails the
# test, and libFuzzer leaves the input that caused it in the test's
# directory as crash-<hash>: that file is the bug report.
set(CF_FUZZ_SECONDS
    10
    CACHE STRING "How long each libFuzzer test runs, in seconds")

# How a harness gets its fuzzing engine. Empty, the default: libFuzzer,
# with -fsanitize=fuzzer on the harness's compile and link, as the fuzz.*
# tests build. OSS-Fuzz's builders pass their engine
# here instead ($LIB_FUZZING_ENGINE: libFuzzer, AFL++'s driver, honggfuzz's
# or the coverage build's), and their compiler flags already instrument
# the code, so the harness is only linked with it.
separate_arguments(cf_fuzz_engine_args UNIX_COMMAND "${CF_FUZZ_ENGINE}")
function(cf_fuzz_engine target)
  if(CF_FUZZ_ENGINE STREQUAL "")
    target_compile_options(${target} PRIVATE -fsanitize=fuzzer)
    target_link_options(${target} PRIVATE -fsanitize=fuzzer)
  else()
    target_link_options(${target} PRIVATE ${cf_fuzz_engine_args})
  endif()
endfunction()

# test_fuzz.c, which both programs here are made from, is in lib/config/tests
# and includes the helpers every test shares.
include_directories(${CMAKE_SOURCE_DIR}/tests/support)

# The deterministic fuzzer's corpora, written as files.
add_executable(fuzz_seeds ${CMAKE_SOURCE_DIR}/lib/config/tests/test_fuzz.c)
target_compile_definitions(fuzz_seeds PRIVATE CF_FUZZ_SEEDS=1)
target_link_libraries(fuzz_seeds PRIVATE configforge)
configforge_apply_analysis(fuzz_seeds)
add_test(NAME fuzz.seeds COMMAND fuzz_seeds)
set_tests_properties(fuzz.seeds PROPERTIES FIXTURES_SETUP FUZZ_SEEDS LABELS
                                           fuzz)

# The order is CF_FUZZ_TARGET's numbering in libfuzzer.c; YAML only in a
# build that has it.
set(readers
    json
    json5
    ini
    toml
    dotenv
    image
    replay
    argv)
if(CF_WITH_YAML)
  list(APPEND readers yaml)
endif()
if(CF_WITH_XML)
  list(APPEND readers xml)
endif()
if(CF_WITH_PROPERTIES)
  list(APPEND readers properties)
endif()
if(CF_WITH_HTML)
  list(APPEND readers html)
endif()
if(CF_WITH_CSV)
  list(APPEND readers csv tsv)
endif()
if(CF_WITH_JSONL)
  list(APPEND readers jsonl)
endif()
if(CF_WITH_CBOR)
  list(APPEND readers cbor)
endif()
if(CF_WITH_MSGPACK)
  list(APPEND readers msgpack)
endif()
if(CF_WITH_BSON)
  list(APPEND readers bson)
endif()
if(CF_WITH_UBJSON)
  list(APPEND readers ubjson)
endif()
if(CF_WITH_SMILE)
  list(APPEND readers smile)
endif()
if(CF_WITH_ION)
  list(APPEND readers ion)
endif()
if(CF_WITH_BENCODE)
  list(APPEND readers bencode)
endif()
if(CF_WITH_AVRO)
  list(APPEND readers avro)
endif()
if(CF_WITH_HCL)
  list(APPEND readers hcl)
endif()
if(CF_WITH_HOCON)
  list(APPEND readers hocon)
endif()
if(CF_WITH_KDL)
  list(APPEND readers kdl)
endif()
if(CF_WITH_PLIST)
  list(APPEND readers plist bplist)
endif()
if(CF_WITH_TLV)
  list(APPEND readers tlv ber der simple tlv_free)
endif()
if(CF_WITH_PROTOBUF)
  list(APPEND readers protobuf protobuf_set)
endif()
if(CF_WITH_THRIFT)
  list(APPEND readers thrift thrift_schema)
endif()
if(CF_WITH_FLATBUFFERS)
  list(APPEND readers flatbuffers flatbuffers_schema)
endif()
if(CF_WITH_CAPNP)
  list(APPEND readers capnp capnp_schema)
endif()
if(CF_WITH_LAZY AND CF_WITH_DOM)
  list(APPEND readers lazy)
endif()
if(CF_WITH_SCHEMA AND CF_WITH_JSON)
  list(APPEND readers contract)
endif()
# Each reader's number is its place in the whole list, not in the list
# this build has: with YAML out and XML in, counting would have given
# XML the number libfuzzer.c reads as YAML's.
set(all_readers
    json
    ini
    toml
    dotenv
    image
    replay
    argv
    yaml
    xml
    properties
    json5
    cbor
    tlv
    ber
    msgpack
    der
    simple
    lazy
    bson
    ubjson
    smile
    ion
    bencode
    bplist
    plist
    hcl
    hocon
    kdl
    tlv_free
    avro
    protobuf
    protobuf_set
    thrift
    thrift_schema
    flatbuffers
    flatbuffers_schema
    capnp
    capnp_schema
    contract
    csv
    tsv
    html
    jsonl)
# The readers of text that is UTF-8 and nothing else (D-108): each has a
# second seed, a document with a byte that is not, so the refusal is fuzzed.
set(utf8_readers
    json
    json5
    ini
    toml
    yaml
    properties
    csv
    tsv
    jsonl
    html
    dotenv
    hcl
    hocon
    kdl)
foreach(reader ${readers})
  set(seeds seed_${reader})
  if(reader STREQUAL "image")
    # M-12: a major 1 image beside the major 2 one the seeds program writes.
    set(seeds ${seeds},${CF_REPO_ROOT}/tests/support/data/image-v1.cfgb)
  endif()
  if(reader STREQUAL "lazy")
    # M-15: JSON, JSON5 and CBOR, each input read as all three.
    set(seeds seed_json,seed_json5)
    if(CF_WITH_CBOR)
      set(seeds ${seeds},seed_cbor)
    endif()
  endif()
  if(reader STREQUAL "tlv_free")
    # X-13: a document for each layout of test_fuzz.c's fz_free.
    set(seeds seed_free_0)
    foreach(n RANGE 1 5)
      set(seeds ${seeds},seed_free_${n})
    endforeach()
  endif()
  if(reader STREQUAL "protobuf")
    # X-22: what Google's library wrote (protobuf_vectors.h).
    set(seeds
        seed_protobuf_0,seed_protobuf_1,seed_protobuf_2,seed_protobuf_3,seed_protobuf_4
    )
    set(seeds ${seeds},seed_protobuf_ext)
  endif()
  if(reader STREQUAL "protobuf_set")
    set(seeds seed_protobuf_set,seed_protobuf_ext_set)
  endif()
  if(reader STREQUAL "thrift")
    # X-23: what Apache's library wrote (thrift_vectors.h).
    set(seeds seed_thrift_0)
    foreach(n RANGE 1 7)
      set(seeds ${seeds},seed_thrift_${n})
    endforeach()
  endif()
  if(reader STREQUAL "flatbuffers")
    # What the format's own compiler wrote (flatbuffers_vectors.h).
    set(seeds seed_flatbuffers_0)
    foreach(n RANGE 1 3)
      set(seeds ${seeds},seed_flatbuffers_${n})
    endforeach()
  endif()
  if(reader STREQUAL "capnp")
    # What the format's own compiler wrote (capnp_vectors.h).
    set(seeds seed_capnp_0)
    foreach(n RANGE 1 5)
      set(seeds ${seeds},seed_capnp_${n})
    endforeach()
  endif()
  if(reader IN_LIST utf8_readers)
    set(seeds ${seeds},seed_${reader}_utf8)
  endif()
  list(FIND all_readers ${reader} target)
  math(EXPR target "${target} + 1")
  add_executable(fuzz_${reader} libfuzzer.c)
  target_compile_definitions(fuzz_${reader} PRIVATE CF_FUZZ_TARGET=${target})
  target_link_libraries(fuzz_${reader} PRIVATE configforge)
  configforge_apply_analysis(fuzz_${reader})
  cf_fuzz_engine(fuzz_${reader})
  file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/corpus_${reader}")
  add_test(
    NAME fuzz.${reader}
    COMMAND fuzz_${reader} corpus_${reader} -max_total_time=${CF_FUZZ_SECONDS}
            -max_len=8192 -seed_inputs=${seeds} -print_final_stats=1)
  math(EXPR limit "${CF_FUZZ_SECONDS} * 3 + 60")
  set_tests_properties(
    fuzz.${reader}
    PROPERTIES FIXTURES_REQUIRED
               FUZZ_SEEDS
               LABELS
               fuzz
               TIMEOUT
               ${limit})
endforeach()

# D-109: a random document through a random chain of the six writing
# formats, each hop held to the table of what a format can hold
# (tests/codec/chain.h). Not one of the readers: it has no reader number.
# The seeds are written here: the bytes are ASCII digits, which modulo 8, 4
# and 6 are the numbers (source, hops less one, one writer a hop), so a
# digit is its own number.
if(CF_WITH_EMIT
   AND CF_WITH_REAL
   AND CF_WITH_INI
   AND CF_WITH_JSON
   AND CF_WITH_TOML
   AND CF_WITH_YAML
   AND CF_WITH_CBOR)
  set(chain_dir "${CMAKE_CURRENT_BINARY_DIR}")
  file(WRITE "${chain_dir}/fuzz_chain_seed1"
       "1131{\"a\": 1, \"b\": [true, null]}")
  file(WRITE "${chain_dir}/fuzz_chain_seed2" "001[s]\nk = v\n")
  file(WRITE "${chain_dir}/fuzz_chain_seed3" "3154[s]\nk = 1\n")
  # A table whose only member is a list of one multi-line text, YAML to INI:
  # INI holds neither the text nor an empty list nor, then, the table.
  file(WRITE "${chain_dir}/fuzz_chain_seed4" "400b:\n  b: [t\n\n    v]\n")
  add_executable(fuzz_chain chain.c
                            ${CMAKE_SOURCE_DIR}/tools/codec/convert_core.c)
  target_include_directories(fuzz_chain PRIVATE ${CMAKE_SOURCE_DIR}/tools/codec
                                                ${CMAKE_SOURCE_DIR}/tests/codec)
  target_link_libraries(fuzz_chain PRIVATE configforge_serialize)
  configforge_apply_analysis(fuzz_chain)
  cf_fuzz_engine(fuzz_chain)
  file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/corpus_chain")
  set(chain_seeds fuzz_chain_seed1 fuzz_chain_seed2 fuzz_chain_seed3
                  fuzz_chain_seed4)
  string(REPLACE ";" "," chain_seeds "${chain_seeds}")
  add_test(
    NAME fuzz.chain
    COMMAND fuzz_chain corpus_chain -max_total_time=${CF_FUZZ_SECONDS}
            -max_len=8192 -seed_inputs=${chain_seeds} -print_final_stats=1)
  math(EXPR limit "${CF_FUZZ_SECONDS} * 3 + 60")
  set_tests_properties(fuzz.chain PROPERTIES LABELS fuzz TIMEOUT ${limit})
endif()

# Q-2: a document as a script of SQL, run in SQLite and held to the document.
if(CF_WITH_EMIT
   AND CF_WITH_SQLITE
   AND CF_WITH_JSON)
  set(sql_dir "${CMAKE_CURRENT_BINARY_DIR}")
  file(WRITE "${sql_dir}/fuzz_sql_seed1"
       "0{\"a'b\": [1, 79.0116619, true, null, \"'); -- \\r\\n{r}\"]}")
  file(WRITE "${sql_dir}/fuzz_sql_seed2" "5a: [x, 'it''s', {b: 1e300}]\n")
  file(WRITE "${sql_dir}/fuzz_sql_seed3" "2[a.\"b;c\"]\nd = -0.0\n")
  add_executable(
    fuzz_sql
    sql.c ${CMAKE_SOURCE_DIR}/tools/codec/sql_out.c
    ${CMAKE_SOURCE_DIR}/tools/codec/sql_records.c
    ${CMAKE_SOURCE_DIR}/tools/codec/convert_core.c
    ${CMAKE_SOURCE_DIR}/tools/node_path.c)
  target_compile_definitions(fuzz_sql PRIVATE CF_INTERNAL_API=1)
  target_include_directories(fuzz_sql PRIVATE ${CMAKE_SOURCE_DIR}/tools/codec
                                              ${CF_SQLITE_INCLUDE_DIR})
  target_link_libraries(fuzz_sql PRIVATE configforge_serialize
                                         ${CF_SQLITE_LIBRARY})
  configforge_apply_analysis(fuzz_sql)
  cf_fuzz_engine(fuzz_sql)
  file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/corpus_sql")
  add_test(
    NAME fuzz.sql
    COMMAND
      fuzz_sql corpus_sql -max_total_time=${CF_FUZZ_SECONDS} -max_len=8192
      -seed_inputs=fuzz_sql_seed1,fuzz_sql_seed2,fuzz_sql_seed3
      -print_final_stats=1)
  math(EXPR limit "${CF_FUZZ_SECONDS} * 3 + 60")
  set_tests_properties(fuzz.sql PROPERTIES LABELS fuzz TIMEOUT ${limit})
endif()

# Q-10: any bytes as JSON Lines, held to JSON's reader a line at a time.
if(CF_WITH_JSONL
   AND CF_WITH_EMIT
   AND CF_WITH_DOM)
  add_executable(fuzz_jsonl_lines jsonl.c)
  target_link_libraries(fuzz_jsonl_lines PRIVATE configforge)
  configforge_apply_analysis(fuzz_jsonl_lines)
  cf_fuzz_engine(fuzz_jsonl_lines)
  file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/corpus_jsonl_lines")
  add_test(
    NAME fuzz.jsonl_lines
    COMMAND
      fuzz_jsonl_lines corpus_jsonl_lines -max_total_time=${CF_FUZZ_SECONDS}
      -max_len=8192 -seed_inputs=seed_jsonl,seed_jsonl_utf8
      -print_final_stats=1)
  math(EXPR limit "${CF_FUZZ_SECONDS} * 3 + 60")
  set_tests_properties(fuzz.jsonl_lines PROPERTIES FIXTURES_REQUIRED FUZZ_SEEDS
                                                   LABELS fuzz TIMEOUT ${limit})
endif()

# Q-4: any bytes as a script of SQL, and what it made as a document.
if(CF_WITH_SQLITE AND CF_WITH_JSON)
  set(q "${CMAKE_SOURCE_DIR}/tools/query")
  set(d "${CMAKE_SOURCE_DIR}/tests/codec/data")
  add_executable(
    fuzz_script
    script.c ${q}/script.c ${q}/whole.c ${q}/source.c ${q}/documents.c
    ${q}/lite.c ${q}/node_view.c ${CMAKE_SOURCE_DIR}/tools/node_path.c
    ${CMAKE_SOURCE_DIR}/tools/codec/convert_core.c)
  target_compile_definitions(fuzz_script PRIVATE CF_INTERNAL_API=1)
  target_include_directories(fuzz_script PRIVATE ${q} ${CF_SQLITE_INCLUDE_DIR})
  target_link_libraries(fuzz_script PRIVATE configforge ${CF_SQLITE_LIBRARY})
  configforge_apply_analysis(fuzz_script)
  cf_fuzz_engine(fuzz_script)
  file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/corpus_script")
  add_test(
    NAME fuzz.script
    COMMAND
      fuzz_script corpus_script -max_total_time=${CF_FUZZ_SECONDS}
      -max_len=8192
      -seed_inputs=${d}/sql-nodes.sqlite.sql,${d}/sql-records.sqlite.sql
      -print_final_stats=1)
  math(EXPR limit "${CF_FUZZ_SECONDS} * 3 + 60")
  set_tests_properties(fuzz.script PROPERTIES LABELS fuzz TIMEOUT ${limit})
endif()

# Q-5: documents to SQL and back, and SQL to documents and back.
if(CF_WITH_SQLITE
   AND CF_WITH_JSON
   AND CF_WITH_REAL)
  set(q "${CMAKE_SOURCE_DIR}/tools/query")
  set(c "${CMAKE_SOURCE_DIR}/tools/codec")
  foreach(shape nodes records)
    file(READ "${CMAKE_SOURCE_DIR}/tests/codec/data/sql-${shape}.json" text)
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/fuzz_sql_both_${shape}" "0${text}")
  endforeach()
  file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/fuzz_sql_both_script"
       "4CREATE TABLE a(b INTEGER PRIMARY KEY, c, d BOOLEAN);\n"
       "INSERT INTO a VALUES(1, 'x', 0), (2, NULL, 1), (3, 1.5, 1);\n")
  file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/fuzz_sql_both_made"
       "8The bytes that choose the rows, the columns and the values of each.")
  add_executable(
    fuzz_sql_both
    sql_both.c ${q}/script.c ${q}/whole.c ${q}/source.c ${q}/documents.c
    ${q}/lite.c ${q}/node_view.c ${c}/convert_core.c ${c}/sql_out.c
    ${c}/sql_records.c ${CMAKE_SOURCE_DIR}/tools/node_path.c)
  target_compile_definitions(fuzz_sql_both PRIVATE CF_INTERNAL_API=1)
  target_include_directories(fuzz_sql_both PRIVATE ${q} ${c}
                                                   ${CF_SQLITE_INCLUDE_DIR})
  target_link_libraries(fuzz_sql_both PRIVATE configforge ${CF_SQLITE_LIBRARY})
  configforge_apply_analysis(fuzz_sql_both)
  cf_fuzz_engine(fuzz_sql_both)
  file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/corpus_sql_both")
  set(seeds fuzz_sql_both_nodes,fuzz_sql_both_records,fuzz_sql_both_script,fuzz_sql_both_made)
  add_test(NAME fuzz.sql_both
           COMMAND fuzz_sql_both corpus_sql_both -max_total_time=${CF_FUZZ_SECONDS}
                   -max_len=8192 -seed_inputs=${seeds} -print_final_stats=1)
  math(EXPR limit "${CF_FUZZ_SECONDS} * 3 + 60")
  set_tests_properties(fuzz.sql_both PROPERTIES LABELS fuzz TIMEOUT ${limit})
endif()

# Y-16, Y-17: any bytes to a built-in unpacking method. The seeds are files:
# a document, one with every optional part, two in a row and one of zeros.
set(unpack_methods "")
if(CF_WITH_ZLIB OR CF_WITH_INFLATE)
  list(APPEND unpack_methods gzip)
endif()
if(CF_WITH_ZSTD)
  list(APPEND unpack_methods zstd)
endif()
if(CF_WITH_LZMA)
  list(APPEND unpack_methods xz)
endif()
if(CF_WITH_LZ4)
  list(APPEND unpack_methods lz4)
endif()
foreach(method ${unpack_methods})
  set(t fuzz_unpack_${method})
  add_executable(${t} unpack.c)
  target_compile_definitions(${t}
                             PRIVATE CF_FUZZ_METHOD=cf_${method}_unpacker)
  target_link_libraries(${t} PRIVATE configforge)
  configforge_apply_analysis(${t})
  cf_fuzz_engine(${t})
  file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/corpus_unpack_${method}")
  add_test(
    NAME fuzz.unpack_${method}
    COMMAND
      ${t} corpus_unpack_${method} "${CMAKE_CURRENT_SOURCE_DIR}/${method}"
      -max_total_time=${CF_FUZZ_SECONDS} -max_len=8192 -print_final_stats=1)
  math(EXPR limit "${CF_FUZZ_SECONDS} * 3 + 60")
  set_tests_properties(fuzz.unpack_${method} PROPERTIES LABELS fuzz TIMEOUT
                                                        ${limit})
endforeach()

# Y-21-m: the built-in inflate and zlib over the same bytes, whatever the
# build's own gzip is; there is no difference to document.
if(CF_WITH_COMPRESS)
  find_path(CF_FUZZ_ZLIB_INCLUDE_DIR zlib.h)
  find_library(CF_FUZZ_ZLIB_LIBRARY NAMES z zlib)
  if(CF_FUZZ_ZLIB_INCLUDE_DIR AND CF_FUZZ_ZLIB_LIBRARY)
    add_executable(fuzz_inflate_diff inflate_diff.c)
    target_include_directories(
      fuzz_inflate_diff PRIVATE ${CF_FUZZ_ZLIB_INCLUDE_DIR}
                                ${CMAKE_SOURCE_DIR}/lib/compress/src)
    target_link_libraries(fuzz_inflate_diff PRIVATE configforge
                                                    ${CF_FUZZ_ZLIB_LIBRARY})
    configforge_apply_analysis(fuzz_inflate_diff)
    cf_fuzz_engine(fuzz_inflate_diff)
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/corpus_inflate_diff")
    add_test(
      NAME fuzz.inflate_diff
      COMMAND
        fuzz_inflate_diff corpus_inflate_diff
        "${CMAKE_CURRENT_SOURCE_DIR}/inflate"
        -max_total_time=${CF_FUZZ_SECONDS} -max_len=4096 -print_final_stats=1)
    math(EXPR limit "${CF_FUZZ_SECONDS} * 3 + 60")
    set_tests_properties(fuzz.inflate_diff PROPERTIES LABELS fuzz TIMEOUT
                                                      ${limit})
  endif()
endif()

# Y-39-m: a pattern and a text, with a NUL between them.
if(CF_WITH_PATTERN)
  add_executable(fuzz_regex regex.c)
  target_link_libraries(fuzz_regex PRIVATE configforge)
  configforge_apply_analysis(fuzz_regex)
  cf_fuzz_engine(fuzz_regex)
  file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/corpus_regex")
  add_test(
    NAME fuzz.regex
    COMMAND
      fuzz_regex corpus_regex "${CMAKE_CURRENT_SOURCE_DIR}/regex"
      -max_total_time=${CF_FUZZ_SECONDS} -max_len=1024 -print_final_stats=1)
  math(EXPR limit "${CF_FUZZ_SECONDS} * 3 + 60")
  set_tests_properties(fuzz.regex PROPERTIES LABELS fuzz TIMEOUT ${limit})
endif()

# N-12: the same bytes to the YAML codec read through the built-in parser
# and to the one read through libyaml, in one process; a difference that
# yamldiff.known does not document aborts. Built where libyaml is found,
# by the names backends.cmake uses; without it there is no such target.
# An exploratory target, run by hand and nightly (the yamldiff job of
# ci.yml), never by ctest: a new class of difference must not turn a
# per-push run red.
if(CF_WITH_YAML)
  find_path(CF_LIBYAML_INCLUDE_DIR yaml.h)
  find_library(CF_LIBYAML_LIBRARY NAMES yaml libyaml yaml-0)
  if(CF_LIBYAML_INCLUDE_DIR AND CF_LIBYAML_LIBRARY)
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/seed_yamldiff"
         "a: 1\nb: [x, y]\nc:\n  d: \"e\"\n")
    add_executable(fuzz_yamldiff yamldiff.c diff_known.c yamldiff_builtin.c
                                 yamldiff_libyaml.c)
    target_include_directories(
      fuzz_yamldiff PRIVATE ${CF_LIBYAML_INCLUDE_DIR}
                            ${CMAKE_SOURCE_DIR}/lib/serialize/src)
    target_compile_definitions(
      fuzz_yamldiff
      PRIVATE "YD_KNOWN=\"${CMAKE_CURRENT_SOURCE_DIR}/yamldiff.known\"")
    target_link_libraries(fuzz_yamldiff PRIVATE configforge_serialize
                                                ${CF_LIBYAML_LIBRARY})
    configforge_apply_analysis(fuzz_yamldiff)
    cf_fuzz_engine(fuzz_yamldiff)
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/corpus_yamldiff")

    # The scan sides (anchor-name, flow-question, last-spaces, unicode-break,
    # mark-column) cover a difference only where the input without their feature agrees.
    # yamldiff_rules has every rule but the flow-map key one, so `{o\n: 1}` is
    # an undocumented difference: alone it aborts, and with a scan side's
    # feature beside it it must still abort; the feature alone passes. Not a
    # fuzz run: one input each, deterministic.
    # file(READ), not file(STRINGS): a rule's text holds `;`, a list separator
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/yamldiff.known" yd_rules)
    string(REGEX REPLACE "[^\n]*did not find expected ',' or '}'[^\n]*\n" "" yd_rules
                         "${yd_rules}")
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/yamldiff_rules.known" "${yd_rules}")
    add_executable(fuzz_yamldiff_rules yamldiff.c diff_known.c
                                       yamldiff_builtin.c yamldiff_libyaml.c)
    target_include_directories(
      fuzz_yamldiff_rules PRIVATE ${CF_LIBYAML_INCLUDE_DIR}
                                  ${CMAKE_SOURCE_DIR}/lib/serialize/src)
    target_compile_definitions(
      fuzz_yamldiff_rules
      PRIVATE "YD_KNOWN=\"${CMAKE_CURRENT_BINARY_DIR}/yamldiff_rules.known\"")
    target_link_libraries(fuzz_yamldiff_rules PRIVATE configforge_serialize
                                                      ${CF_LIBYAML_LIBRARY})
    configforge_apply_analysis(fuzz_yamldiff_rules)
    cf_fuzz_engine(fuzz_yamldiff_rules)
    # name and whether the run aborts; the inputs are in yamldiff_rules/
    foreach(case IN ITEMS plain:0 other:1 ubreak:1 anchor:1 flowq:1 flowc:1 flowqcomm:1 ubreak.alone:0
                          anchor.alone:0 anchorbom.alone:0 mark:1 mark.alone:0 flowq.alone:0 flowqcomm.alone:0 flowqquote.alone:0 flowc.alone:0 last.alone:0)
      string(REPLACE ":" ";" parts "${case}")
      list(GET parts 0 name)
      list(GET parts 1 fails)
      # a crash's artifact goes into the build tree, not the source
      add_test(NAME fuzz.yamldiff.rules.${name}
               COMMAND fuzz_yamldiff_rules
                       "-artifact_prefix=${CMAKE_CURRENT_BINARY_DIR}/yamldiff_rules_"
                       "${CMAKE_CURRENT_SOURCE_DIR}/yamldiff_rules/${name}.yaml")
      set_tests_properties(fuzz.yamldiff.rules.${name} PROPERTIES LABELS fuzz
                                                                  WILL_FAIL ${fails})
    endforeach()
    # the verdict on a scan side's copy, the readers left out: a copy too
    # large to compare is a difference, so the scan side waives nothing
    add_executable(yamldiff_verdict_test yamldiff_verdict_test.c)
    configforge_apply_analysis(yamldiff_verdict_test)
    add_test(NAME fuzz.yamldiff.rules.verdict COMMAND yamldiff_verdict_test)
    set_tests_properties(fuzz.yamldiff.rules.verdict PROPERTIES LABELS fuzz)
  else()
    message(STATUS "fuzz.yamldiff: libyaml not found, not built")
  endif()
endif()

# K-4a: the same bytes to ConfigForge's JSON reader and to yyjson, in one
# process; a difference that jsondiff.known does not document aborts. yyjson
# is the commit bench/compare/libraries.cmake pins, in the directory
# `cmake -DLIBS=<dir> -P scripts/bench/fetch.cmake` fills, given here as
# -DCF_DIFF_LIBS=<dir>; without it there is no such target. Exploratory, as
# fuzz_yamldiff: run by hand and nightly (the diffs job of ci.yml), never
# by ctest, but for one deterministic case, the seed, which must pass. It
# needs the real numbers too: the seed holds 1.5, which a build without them
# refuses and yyjson reads.
set(CF_DIFF_LIBS
    ""
    CACHE PATH
          "The directory scripts/bench/fetch.cmake fetched the libraries into")
if(CF_WITH_JSON AND CF_WITH_REAL)
  if(CF_DIFF_LIBS AND EXISTS "${CF_DIFF_LIBS}/yyjson/src/yyjson.c")
    # yyjson is its own C, built with its own settings but instrumented as
    # the harness is, so coverage guides the fuzzer through it too
    add_library(cf_diff_yyjson STATIC "${CF_DIFF_LIBS}/yyjson/src/yyjson.c")
    set_target_properties(cf_diff_yyjson PROPERTIES C_STANDARD 99)
    target_include_directories(cf_diff_yyjson
                               PUBLIC "${CF_DIFF_LIBS}/yyjson/src")
    configforge_apply_analysis(cf_diff_yyjson)
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/seed_jsondiff"
         "{\"a\": 1, \"b\": [true, null], \"c\": {\"d\": \"e\", \"f\": 1.5}}")
    add_executable(fuzz_jsondiff jsondiff.c diff_known.c)
    target_include_directories(fuzz_jsondiff
                               PRIVATE ${CMAKE_SOURCE_DIR}/tests/conformance)
    target_compile_definitions(
      fuzz_jsondiff
      PRIVATE "JD_KNOWN=\"${CMAKE_CURRENT_SOURCE_DIR}/jsondiff.known\"")
    target_link_libraries(fuzz_jsondiff PRIVATE configforge_serialize
                                                cf_diff_yyjson)
    configforge_apply_analysis(fuzz_jsondiff)
    cf_fuzz_engine(fuzz_jsondiff)
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/corpus_jsondiff")
    add_test(
      NAME fuzz.jsondiff.seed
      COMMAND
        fuzz_jsondiff
        "-artifact_prefix=${CMAKE_CURRENT_BINARY_DIR}/jsondiff_seed_"
        "${CMAKE_CURRENT_BINARY_DIR}/seed_jsondiff")
    set_tests_properties(fuzz.jsondiff.seed PROPERTIES LABELS fuzz)
  else()
    message(
      STATUS
        "fuzz.jsondiff: no yyjson in CF_DIFF_LIBS (scripts/bench/fetch.cmake), not built"
    )
  endif()
endif()

# tinycbor-version.h.in reads PROJECT_VERSION_MAJOR and _MINOR: set in a
# function, so that they are not the project's for the rest of the directory.
function(cd_tinycbor_version in out)
  set(PROJECT_VERSION_MAJOR 7)
  set(PROJECT_VERSION_MINOR 1)
  configure_file("${in}" "${out}")
endfunction()

# K-4c: the same bytes to ConfigForge's CBOR reader and to tinycbor, as
# fuzz_jsondiff does for JSON; a difference that cbordiff.known does not
# document aborts. tinycbor is the commit bench/compare/libraries.cmake pins,
# in CF_DIFF_LIBS (above); the sources and the two headers it generates are
# those of bench/compare/libs/tinycbor.cmake. Exploratory, as fuzz_jsondiff:
# run by hand and nightly (the diffs job of ci.yml), never by ctest, but for
# one deterministic case, the seed, which must pass.
if(CF_WITH_CBOR AND CF_WITH_REAL)
  if(CF_DIFF_LIBS AND EXISTS "${CF_DIFF_LIBS}/tinycbor/src/cborparser.c")
    set(cd_gen "${CMAKE_CURRENT_BINARY_DIR}/gen_tinycbor")
    file(MAKE_DIRECTORY "${cd_gen}")
    configure_file("${CF_DIFF_LIBS}/tinycbor/src/tinycbor-export.h.in"
                   "${cd_gen}/tinycbor-export.h" COPYONLY)
    cd_tinycbor_version("${CF_DIFF_LIBS}/tinycbor/src/tinycbor-version.h.in"
                        "${cd_gen}/tinycbor-version.h")
    # tinycbor is its own C, instrumented as the harness is
    add_library(
      cf_diff_tinycbor STATIC
      "${CF_DIFF_LIBS}/tinycbor/src/cborparser.c"
      "${CF_DIFF_LIBS}/tinycbor/src/cborvalidation.c"
      "${CF_DIFF_LIBS}/tinycbor/src/cborerrorstrings.c"
      "${CF_DIFF_LIBS}/tinycbor/src/cborparser_dup_string.c"
      "${CF_DIFF_LIBS}/tinycbor/src/cborparser_float.c")
    set_target_properties(cf_diff_tinycbor PROPERTIES C_STANDARD 99)
    target_include_directories(
      cf_diff_tinycbor PUBLIC "${CF_DIFF_LIBS}/tinycbor/src" "${cd_gen}")
    target_compile_definitions(cf_diff_tinycbor PUBLIC CBOR_STATIC_DEFINE)
    configforge_apply_analysis(cf_diff_tinycbor)
    # {"a": 1}; CMake cannot write a byte above 127, printf (this target is
    # libFuzzer's, so POSIX) does
    execute_process(COMMAND printf "\\241aa\\001"
                    OUTPUT_FILE "${CMAKE_CURRENT_BINARY_DIR}/seed_cbordiff")
    add_executable(fuzz_cbordiff cbordiff.c diff_known.c)
    target_include_directories(fuzz_cbordiff
                               PRIVATE ${CMAKE_SOURCE_DIR}/tests/conformance)
    target_compile_definitions(
      fuzz_cbordiff
      PRIVATE "CD_KNOWN=\"${CMAKE_CURRENT_SOURCE_DIR}/cbordiff.known\"")
    target_link_libraries(fuzz_cbordiff PRIVATE configforge_serialize
                                                cf_diff_tinycbor)
    # tinycbor's header needs stdbool: this one harness is C99
    set_target_properties(fuzz_cbordiff PROPERTIES C_STANDARD 99)
    configforge_apply_analysis(fuzz_cbordiff)
    target_compile_options(fuzz_cbordiff PRIVATE -fsanitize=fuzzer)
    target_link_options(fuzz_cbordiff PRIVATE -fsanitize=fuzzer)
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/corpus_cbordiff")
    add_test(
      NAME fuzz.cbordiff.seed
      COMMAND
        fuzz_cbordiff
        "-artifact_prefix=${CMAKE_CURRENT_BINARY_DIR}/cbordiff_seed_"
        "${CMAKE_CURRENT_BINARY_DIR}/seed_cbordiff")
    set_tests_properties(fuzz.cbordiff.seed PROPERTIES LABELS fuzz)
  else()
    message(
      STATUS
        "fuzz.cbordiff: no tinycbor in CF_DIFF_LIBS (scripts/bench/fetch.cmake), not built"
    )
  endif()
endif()

# K-4b: the same bytes to ConfigForge's TOML reader and to tomlc17, as
# fuzz_jsondiff does for JSON; a difference that tomldiff.known does not
# document aborts. tomlc17 is the commit bench/compare/libraries.cmake pins
# (one C file), in the same CF_DIFF_LIBS directory. Exploratory too: only its
# seed is a ctest test. The seed holds 1.5, which a build without the real
# numbers refuses.
if(CF_WITH_TOML AND CF_WITH_REAL)
  if(CF_DIFF_LIBS AND EXISTS "${CF_DIFF_LIBS}/tomlc17/src/tomlc17.c")
    # tomlc17 is C17: built as such, instrumented as the harness is
    add_library(cf_diff_tomlc17 STATIC "${CF_DIFF_LIBS}/tomlc17/src/tomlc17.c")
    set_target_properties(cf_diff_tomlc17 PROPERTIES C_STANDARD 17)
    target_include_directories(cf_diff_tomlc17
                               PUBLIC "${CF_DIFF_LIBS}/tomlc17/src")
    configforge_apply_analysis(cf_diff_tomlc17)
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/seed_tomldiff" "[s]\nk = 1\n")
    # the boundaries of the judged sides: DBL_MIN, for which glibc's strtod
    # reports ERANGE, and a leap second
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/seed_tomldiff_min"
         "t = 2.2250738585072012e-308\n")
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/seed_tomldiff_leap" "t = 12:34:60\n")
    # the year 0, whose February has 29 days
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/seed_tomldiff_year"
         "a = 0000-02-29\nb = 0000-10-28T12:34:60Z\n")
    # Both documented differences in one document; preserve the bare key,
    # the quoted time-like text and CRLF source coordinates.
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/seed_tomldiff_compose"
         "1e-331 = 0\r\n1 = 0\r\nlabel = '12:34:60'\r\nt = 12:34:60\r\nx = 1e-331\r\n")
    # a lone CR before a CRLF: both readers refuse it, so tomlc17's copy must
    # still hold it
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/seed_tomldiff_cr" "a = 1\r\r\nb = 2\r\n")
    # a judged difference and a documented one: tomlc17 refuses the float, and
    # the copy without it for its limit of 10 key parts
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/seed_tomldiff_parts"
         "x = 1e-331\na.b.c.d.e.f.g.h.i.j.k = 0\n")
    add_executable(fuzz_tomldiff tomldiff.c diff_known.c)
    target_compile_definitions(
      fuzz_tomldiff
      PRIVATE "TD_KNOWN=\"${CMAKE_CURRENT_SOURCE_DIR}/tomldiff.known\"")
    target_link_libraries(fuzz_tomldiff PRIVATE configforge_serialize
                                                cf_diff_tomlc17)
    # tomlc17.h needs inline and stdbool: this one harness is C99
    set_target_properties(fuzz_tomldiff PROPERTIES C_STANDARD 99)
    configforge_apply_analysis(fuzz_tomldiff)
    target_compile_options(fuzz_tomldiff PRIVATE -fsanitize=fuzzer)
    target_link_options(fuzz_tomldiff PRIVATE -fsanitize=fuzzer)
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/corpus_tomldiff")
    add_test(
      NAME fuzz.tomldiff.seed
      COMMAND
        fuzz_tomldiff
        "-artifact_prefix=${CMAKE_CURRENT_BINARY_DIR}/tomldiff_seed_"
        "${CMAKE_CURRENT_BINARY_DIR}/seed_tomldiff"
        "${CMAKE_CURRENT_BINARY_DIR}/seed_tomldiff_min"
        "${CMAKE_CURRENT_BINARY_DIR}/seed_tomldiff_leap"
        "${CMAKE_CURRENT_BINARY_DIR}/seed_tomldiff_year"
        "${CMAKE_CURRENT_BINARY_DIR}/seed_tomldiff_compose"
        "${CMAKE_CURRENT_BINARY_DIR}/seed_tomldiff_cr"
        "${CMAKE_CURRENT_BINARY_DIR}/seed_tomldiff_parts")
    set_tests_properties(fuzz.tomldiff.seed PROPERTIES LABELS fuzz)
  else()
    message(
      STATUS
        "fuzz.tomldiff: no tomlc17 in CF_DIFF_LIBS (scripts/bench/fetch.cmake), not built"
    )
  endif()
endif()

# K-4d: the same bytes to ConfigForge's XML reader and to libxml2's SAX2
# parser, well-formedness only; a difference that xmldiff.known does not
# document aborts. libxml2 is the commit bench/compare/libraries.cmake pins
# (-DFUZZ=ON to scripts/bench/fetch.cmake), in CF_DIFF_LIBS; without it there
# is no such target. It is built here from its own sources and a C compiler
# alone, as a static library of this target only: no iconv, zlib, lzma, ICU,
# HTTP, threads, modules, programs or tests, and nothing is installed. It
# loads nothing from outside (XML_PARSE_NONET, XML_PARSE_NO_XXE; no DTD, no
# entity substitution). Exploratory, as fuzz_jsondiff, but for one
# deterministic case, the seed, which must pass.
if(CF_WITH_XML)
  if(CF_DIFF_LIBS AND EXISTS "${CF_DIFF_LIBS}/libxml2/parser.c")
    set(BUILD_SHARED_LIBS OFF)
    set(LIBXML2_WITH_ICONV OFF)
    set(LIBXML2_WITH_ICU OFF)
    set(LIBXML2_WITH_ZLIB OFF)
    set(LIBXML2_WITH_LZMA OFF)
    set(LIBXML2_WITH_HTTP OFF)
    set(LIBXML2_WITH_THREADS OFF)
    set(LIBXML2_WITH_MODULES OFF)
    set(LIBXML2_WITH_PYTHON OFF)
    set(LIBXML2_WITH_PROGRAMS OFF)
    set(LIBXML2_WITH_TESTS OFF)
    set(LIBXML2_WITH_DOCS OFF)
    set(LIBXML2_WITH_CATALOG OFF)
    set(LIBXML2_WITH_READLINE OFF)
    set(LIBXML2_INSTALL OFF)
    add_subdirectory("${CF_DIFF_LIBS}/libxml2"
                     "${CMAKE_CURRENT_BINARY_DIR}/libxml2" EXCLUDE_FROM_ALL)
    # Match the other comparison libraries. The analysis helper applies
    # libFuzzer instrumentation only in the default-engine build.
    configforge_apply_analysis(LibXml2)
    file(
      WRITE "${CMAKE_CURRENT_BINARY_DIR}/seed_xmldiff"
      "<config port=\"8080\"><server><host>a.example</host></server><peer>x</peer><peer>y</peer></config>"
    )
    # a second seed with what the first lacks: a prolog and an encoding, a
    # comment, CDATA, character references, a processing instruction
    file(
      WRITE "${CMAKE_CURRENT_BINARY_DIR}/seed_xmldiff_prolog"
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<!-- c --><c a=\"1\"><b><![CDATA[x<y]]></b><d>&amp;&#65;</d><?pi x?></c>"
    )
    add_executable(fuzz_xmldiff xmldiff.c diff_known.c)
    target_compile_definitions(
      fuzz_xmldiff
      PRIVATE "XD_KNOWN=\"${CMAKE_CURRENT_SOURCE_DIR}/xmldiff.known\"")
    target_link_libraries(fuzz_xmldiff PRIVATE configforge_serialize LibXml2)
    configforge_apply_analysis(fuzz_xmldiff)
    cf_fuzz_engine(fuzz_xmldiff)
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/corpus_xmldiff")
    add_test(
      NAME fuzz.xmldiff.seed
      COMMAND
        fuzz_xmldiff
        "-artifact_prefix=${CMAKE_CURRENT_BINARY_DIR}/xmldiff_seed_"
        "${CMAKE_CURRENT_BINARY_DIR}/seed_xmldiff")
    set_tests_properties(fuzz.xmldiff.seed PROPERTIES LABELS fuzz)
    # one input a class of difference xmldiff.known documents (a DOCTYPE, a
    # prefix, mixed content, ..., an encoding libxml2 reads and expat does
    # not): each is read once and must not abort, so each rule is in force
    file(GLOB xd_cases "${CMAKE_CURRENT_SOURCE_DIR}/xmldiff_cases/*.xml")
    list(SORT xd_cases)
    add_test(
      NAME fuzz.xmldiff.cases
      COMMAND
        fuzz_xmldiff
        "-artifact_prefix=${CMAKE_CURRENT_BINARY_DIR}/xmldiff_cases_"
        ${xd_cases})
    set_tests_properties(fuzz.xmldiff.cases PROPERTIES LABELS fuzz)
  else()
    message(
      STATUS
        "fuzz.xmldiff: no libxml2 in CF_DIFF_LIBS (scripts/bench/fetch.cmake -DFUZZ=ON), not built"
    )
  endif()
endif()
