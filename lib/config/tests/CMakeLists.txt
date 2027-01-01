# Every unit test is a plain C89 program returning non-zero on failure.
# No test framework: a framework would be the library's first external
# dependency, and the tests are simple enough not to need one.
#
# These are the tests of the configuration library (D-100): a test belongs to
# the lowest component that holds every configforge/ header it includes,
# and each of these includes configforge.h or another header of config's.
cf_component_tests(config)

set(CF_UNIT_TESTS
    test_keyspace
    test_lex
    test_sources
    test_explain
    test_scale
    test_define
    test_lists
    test_config
    test_golden
    test_serialize
    test_file
    test_compressed
    test_include
    test_expr
    test_writefile
    test_lock
    test_busy
    test_fork
    test_read_once
    test_stable
    test_report
    test_provenance
    test_image
    test_share
    test_iterate
    test_contract
    test_fields
    test_emit
    test_threads
    test_fuzz
    test_starve
    test_oom
    test_oom_paths
    test_derive
    test_watch
    test_complexity
    test_reserved
    test_unicode
    test_usage
    test_help
    test_units
    test_toml
    test_json5
    test_json_text
    test_codec
    test_detect
    test_features
    test_wipe
    test_secrets
    test_shown
    test_marker
    test_digestfn
    test_digestkey
    test_fingerprint
    test_sizing
    test_number_options
    test_number_text
    test_secretlike
    test_diff
    test_diag
    test_relation
    test_relation_within
    test_env_names
    test_schema_ref
    test_textformat
    test_schema
    test_yaml
    test_xml
    test_xml_text
    test_xml_emit
    test_store
    test_secretsdir
    test_properties
    test_weaknesses
    test_write
    test_docedit
    test_docedit_api
    test_overrides
    test_registry
    test_preferences
    test_interpolate
    test_rename
    test_check
    test_maps
    test_members
    test_migrate
    test_null
    test_edges
    test_codec_edges
    test_lex_edges
    test_report_edges
    test_live
    test_reader
    test_predict
    test_log
    test_missing
    test_edit
    test_lifetime
    test_truncate
    test_roundtrip
    test_bom
    test_budget
    test_reason
    test_dirlimits
    test_trusted
    test_credentials
    test_cbor
    test_msgpack
    test_bson
    test_ubjson
    test_smile
    test_ion
    test_bencode
    test_avro
    test_protobuf
    test_thrift
    test_flatbuffers
    test_capnp
    test_hcl
    test_hocon
    test_kdl
    test_plist
    test_bplist
    test_shared
    test_tlv
    test_compose
    test_kinds
    test_encoding
    test_utf8_refused
    test_reader_corpus
    test_places
    test_appfiles
    test_decoder
    test_profiles
    test_search_up
    test_app_profile
    test_serve
    test_misreads
    test_stream_file
    test_fold
    test_file_relative
    test_file_by
    test_describe
    test_nullable
    test_command
    test_subcommand
    test_fields_edit
    test_fields_save
    test_part)

# The descriptor test re-executes itself, so pass the emulator to its child.
if(NOT CMAKE_SYSTEM_NAME STREQUAL "WASI")
  cf_unit_test_executable(test_cloexec ${CF_TEST_LIB})
  add_test(NAME unit.test_cloexec COMMAND test_cloexec
                                          ${CMAKE_CROSSCOMPILING_EMULATOR})
endif()

# The directories test_starve's every-source run reads. C89 has no mkdir.
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/cf_starve.d
     ${CMAKE_CURRENT_BINARY_DIR}/cf_starve_secrets)
# And test_oom_paths's, swept with one allocation refused at a time.
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/cf_oom.d)
# And test_codec's drop-in directory of a codec's own files.
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/cf_codec.d)
# And test_detect's, whose files have no extension.
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/cf_detect.d)
# And test_encoding's, whose files are in another encoding.
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/cf_encoding.d)

# And test_appfiles's: a system place with a drop-in directory, a second one,
# and a user's, as a program's platform would keep them (D-124).
set(cf_appfiles "${CMAKE_CURRENT_BINARY_DIR}/cf_appfiles.d")
file(MAKE_DIRECTORY ${cf_appfiles}/sys1/myapp/conf.d ${cf_appfiles}/sys2/myapp
     ${cf_appfiles}/home/myapp)
file(WRITE ${cf_appfiles}/sys1/myapp/config.ini
     "[server]\nworkers = 2\nhost = sys1\n[log]\nlevel = warn\n")
file(WRITE ${cf_appfiles}/sys1/myapp/conf.d/10-a.ini "[server]\nworkers = 4\n")
file(WRITE ${cf_appfiles}/sys2/myapp/config.ini
     "[server]\nworkers = 3\nhost = sys2\n")
file(WRITE ${cf_appfiles}/home/myapp/config.ini "[server]\nworkers = 16\n")

# And test_app_profile's: a base file and a profile file in a system place
# and in the user's (D-120).
set(cf_profile "${CMAKE_CURRENT_BINARY_DIR}/cf_profile.d")
file(MAKE_DIRECTORY ${cf_profile}/sys1/myapp ${cf_profile}/home/myapp)
file(WRITE ${cf_profile}/sys1/myapp/config.ini
     "[log]\nlevel = warn\n[server]\nhost = sys\n")
file(WRITE ${cf_profile}/sys1/myapp/config.prod.ini "[log]\nlevel = error\n")
file(WRITE ${cf_profile}/home/myapp/config.ini "[server]\nworkers = 3\n")
file(WRITE ${cf_profile}/home/myapp/config.prod.ini
     "[server]\nhost = prod-home\n")

# And test_include's, in a working directory of its own: the directories its
# including and included files lie in.
set(cf_include ${CMAKE_CURRENT_BINARY_DIR}/include)
file(
  MAKE_DIRECTORY
  ${cf_include}/cf_inc
  ${cf_include}/cf_inc/sub
  ${cf_include}/cf_inc/deep
  ${cf_include}/cf_inc/star
  ${cf_include}/cf_inc/star/sub.toml
  ${cf_include}/cf_inc/conf.d
  ${cf_include}/cf_inc/conf.d/frag)
# And test_expr's: the files it writes.
set(cf_expr ${CMAKE_CURRENT_BINARY_DIR}/expr)
file(MAKE_DIRECTORY ${cf_expr}/cf_expr)
# And test_file_relative's: a file is in a directory.
set(cf_relative ${CMAKE_CURRENT_BINARY_DIR}/relative)
file(MAKE_DIRECTORY ${cf_relative}/cf_rel/d)
# WebAssembly (WASI preview 1) has no file notification, so nothing for
# test_watch to watch with; and no shell, so test_file's drop-in
# directory is made here rather than by the test. No processes, sockets or
# file modes either, which three tests are about.
if(CMAKE_SYSTEM_NAME STREQUAL "WASI")
  list(REMOVE_ITEM CF_UNIT_TESTS test_watch test_fork test_serve
       test_writefile)
  file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/cf_confd)
endif()

cf_unit_tests(${CF_UNIT_TESTS})

# Jackson's document with more shared names than a table holds.
target_compile_definitions(
  test_smile
  PRIVATE
    CF_TEST_SMILE_MANY="${CMAKE_CURRENT_SOURCE_DIR}/../../../tests/fixtures/smile/many.smile")

# A schema that pydantic wrote.
target_compile_definitions(
  test_schema_ref
  PRIVATE
    CF_TEST_PYDANTIC="${CMAKE_CURRENT_SOURCE_DIR}/../../../tests/fixtures/schema/pydantic.json")

# test_busy holds a store as another writer does, with a connection of its own.
if(CF_WITH_SQLITE)
  target_include_directories(test_busy PRIVATE ${CF_SQLITE_INCLUDE_DIR})
  target_link_libraries(test_busy PRIVATE ${CF_SQLITE_LIBRARY})
endif()
target_compile_definitions(test_appfiles
                           PRIVATE CF_APPFILES_DIR="${cf_appfiles}")
# test_search_up's: a project with its file at the root and one nearer, a worktree
# whose .git is a file, and a directory that has the name of the file (D-298).
set(cf_search "${CMAKE_CURRENT_BINARY_DIR}/cf_search.d")
file(MAKE_DIRECTORY ${cf_search}/p/.git ${cf_search}/p/a/b ${cf_search}/p/c/d
     ${cf_search}/p/w/x ${cf_search}/p/dir/app.ini)
file(WRITE ${cf_search}/app.ini "n = 9\n")
file(WRITE ${cf_search}/p/app.ini "n = 1\n")
file(WRITE ${cf_search}/p/a/.config/app.ini "n = 2\n")
file(WRITE ${cf_search}/p/w/.git "gitdir: elsewhere\n")
target_compile_definitions(test_search_up PRIVATE CF_SEARCH_DIR="${cf_search}")
set_tests_properties(unit.test_search_up PROPERTIES WORKING_DIRECTORY
                                                    ${cf_search}/p/a/b)
target_compile_definitions(test_app_profile
                           PRIVATE CF_PROFILE_DIR="${cf_profile}")
# Like test_lex below, these exercise the real process command line on Windows.
add_test(NAME unit.test_app_profile.prod COMMAND test_app_profile
                                                 --profile=prod)
add_test(NAME unit.test_app_profile.invalid COMMAND test_app_profile
                                                    --profile=../x)
set_tests_properties(unit.test_include PROPERTIES WORKING_DIRECTORY
                                                  ${cf_include})
set_tests_properties(unit.test_expr PROPERTIES WORKING_DIRECTORY ${cf_expr})
set_tests_properties(unit.test_file_relative PROPERTIES WORKING_DIRECTORY
                                                        ${cf_relative})

# What configforge.h adds for a C11 program (D-53), where the compiler
# can build one. CF_FORCE_PORTABLE turns every later-standard path off,
# so the test has nothing to test there.
if("c_std_11" IN_LIST CMAKE_C_COMPILE_FEATURES AND NOT CF_FORCE_PORTABLE)
  add_executable(test_c11 test_c11.c)
  target_link_libraries(test_c11 PRIVATE ${CF_TEST_LIB})
  set_target_properties(
    test_c11
    PROPERTIES C_STANDARD 11
               C_STANDARD_REQUIRED ON
               C_EXTENSIONS OFF)
  configforge_apply_warnings(test_c11)
  configforge_apply_analysis(test_c11)
  # Analysed as what it is: cppcheck is told C89 for everything else,
  # and would stop at this test's own check that it is C11.
  if(CF_CPPCHECK_TESTS)
    string(REPLACE "--std=c89" "--std=c11" c11_cppcheck "${CF_CPPCHECK_TESTS}")
    set_target_properties(test_c11 PROPERTIES C_CPPCHECK "${c11_cppcheck}")
  endif()
  add_test(NAME unit.test_c11 COMMAND test_c11)
  # D-75 in C11: each definition that must not compile, refused by
  # the words of the check that refused it.
  include(ConfigForgeMustNotCompile)
  set(cf_c11_refused
      "1:a default outside its own range"
      "2:a range whose low end is above its high end"
      "3:a text default longer than its max_len"
      "4:a text default shorter than its min_len"
      "5:a length range whose low end is above its high end"
      "6:a key empty or longer than CF_KEY_MAX"
      "7:required and defaulted at once")
  foreach(entry ${cf_c11_refused})
    string(REPLACE ":" ";" parts "${entry}")
    list(GET parts 0 n)
    list(GET parts 1 why)
    cf_must_not_compile(
      unit.refused.define${n}.c11
      SOURCE
      test_c11.c
      LANG
      C
      STD
      11
      DEFINE
      CF_TEST_REFUSED=${n}
      EXPECT
      "${why}")
  endforeach()
endif()

# A member cf_fields.h's entry cannot fill (Y-56, D-256), where the compiler has
# the means to tell.
if(NOT MSVC AND CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  include(ConfigForgeMustNotCompile)
  foreach(
    entry
    "1:this_member_is_no_array_of_char"
    "2:this_member_is_no_signed_integer"
    "3:this_member_is_no_unsigned_integer"
    "4:this_member_is_no_signed_integer"
    "5:this_member_is_no_array_of_char"
    "6:this_member_is_no_unsigned_integer"
    "7:no member named .+check")
    string(REPLACE ":" ";" parts "${entry}")
    list(GET parts 0 n)
    list(GET parts 1 why)
    cf_must_not_compile(
      unit.refused.field${n}
      SOURCE
      test_fields.c
      LANG
      C
      STD
      90
      DEFINE
      CF_TEST_REFUSED=${n}
      EXPECT
      "${why}")
  endforeach()
endif()

# The internal tier is not declared to a program (D-51, D-88): the
# source is a program's, and the compiler's message names the function.
include(ConfigForgeMustNotCompile)
cf_must_not_compile(
  unit.internal_fenced
  SOURCE
  ${CMAKE_CURRENT_SOURCE_DIR}/fenced.c
  LANG
  C
  STD
  90
  DEFINE
  CF_FENCED=1
  EXPECT
  "cf_ks_count")

# The documents test_codec_edges reads, where they are in the source tree
# (tests/support/data, shared with the tests of the other components).
target_compile_definitions(
  test_codec_edges PRIVATE CF_EDGES_DIR="${CF_REPO_ROOT}/tests/support/data")
# M-12: the major 1 image written before the header grew, kept as bytes.
target_compile_definitions(
  test_image PRIVATE CF_IMAGE_DATA="${CF_REPO_ROOT}/tests/support/data")
# A-7: the hashes of every short document each reader reads, written on the
# code before the escapes were made one function, and held to since.
set(corpus_golden "${CF_REPO_ROOT}/tests/support/data/reader_corpus.golden")
target_compile_definitions(test_reader_corpus
                           PRIVATE CF_READER_CORPUS_GOLDEN="${corpus_golden}")
set_tests_properties(unit.test_reader_corpus PROPERTIES TIMEOUT 600)
# The golden is the built-in YAML parser's: the test must know when it is not.
if(_CF_YAML_LIBYAML)
  target_compile_definitions(test_reader_corpus PRIVATE CF_YAML_LIBYAML=1)
  target_compile_definitions(test_places PRIVATE CF_YAML_LIBYAML=1)
  target_compile_definitions(test_reason PRIVATE CF_YAML_LIBYAML=1)
  target_compile_definitions(test_yaml PRIVATE CF_YAML_LIBYAML=1)
  target_compile_definitions(test_weaknesses PRIVATE CF_YAML_LIBYAML=1)
  target_compile_definitions(test_docedit PRIVATE CF_YAML_LIBYAML=1)
  target_compile_definitions(test_docedit_api PRIVATE CF_YAML_LIBYAML=1)
endif()
if(_CF_YAML_LIBFYAML)
  target_compile_definitions(test_reader_corpus PRIVATE CF_YAML_LIBFYAML=1)
  target_compile_definitions(test_places PRIVATE CF_YAML_LIBFYAML=1)
  target_compile_definitions(test_reason PRIVATE CF_YAML_LIBFYAML=1)
  target_compile_definitions(test_yaml PRIVATE CF_YAML_LIBFYAML=1)
  target_compile_definitions(test_weaknesses PRIVATE CF_YAML_LIBFYAML=1)
  target_compile_definitions(test_docedit PRIVATE CF_YAML_LIBFYAML=1)
  target_compile_definitions(test_docedit_api PRIVATE CF_YAML_LIBFYAML=1)
endif()
# And the inputs a YAML parser once hung on, which test_yaml reads: a hang
# is this test's timeout.
set(conform_data "${CF_REPO_ROOT}/tests/conformance/data")
target_compile_definitions(test_yaml PRIVATE CF_CONFORM_DATA="${conform_data}")
set_tests_properties(unit.test_yaml PROPERTIES TIMEOUT 60)
# test_serialize reads an INI section of 60,000 distinct arrays, which
# took a minute when each rescanned the lines above it and takes seconds
# now: the timeout is what fails if that comes back.
set_tests_properties(unit.test_serialize PROPERTIES TIMEOUT 30)

# Under the libkqueue test build one scenario is the stand-in's to fail,
# not this code's; test_watch.c says which and why.
if(CF_WAKE_KQUEUE
   AND NOT APPLE
   AND NOT CMAKE_SYSTEM_NAME MATCHES "BSD|DragonFly"
   AND TARGET test_watch)
  target_compile_definitions(test_watch PRIVATE CF_TEST_LIBKQUEUE=1)
  # libkqueue opens descriptors of its own (epoll, eventfd) that are not
  # close-on-exec; test_cloexec.c checks the library's own ones only.
  target_compile_definitions(test_cloexec PRIVATE CF_TEST_LIBKQUEUE=1)
endif()

# A directory of its own for the watch test. It asserts that a handle
# goes quiet, and every other test writes its files into the shared
# working directory - which is exactly what the handle watches. Run in
# parallel, the neighbours kept it awake and the test failed on correct
# code.
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/watch)

# The directories test_secretsdir reads, made here because C89 has no
# way to make one.
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/cf_secrets
     ${CMAKE_CURRENT_BINARY_DIR}/cf_secrets_bad)
# And test_dirlimits's, in a working directory of its own: it fills a
# directory with 257 files and makes FIFOs, which nothing else should
# list. The timeout is the test of the cases that used to hang.
set(cf_dirlimits ${CMAKE_CURRENT_BINARY_DIR}/dirlimits)
file(
  MAKE_DIRECTORY
  ${cf_dirlimits}/cf_many.d
  ${cf_dirlimits}/cf_many_secrets
  ${cf_dirlimits}/cf_l
  ${cf_dirlimits}/cf_fifo.d
  ${cf_dirlimits}/cf_fifo_secrets)
set_tests_properties(unit.test_dirlimits PROPERTIES WORKING_DIRECTORY
                                                    ${cf_dirlimits} TIMEOUT 60)
# FIFOs and symbolic links are POSIX's.
if(UNIX AND NOT CMAKE_SYSTEM_NAME STREQUAL "WASI")
  target_compile_definitions(test_dirlimits PRIVATE CF_TEST_FIFO=1)
endif()
# test_limits reads docs/Limits.md, so it is no entry of CF_UNIT_TESTS (its
# loop registers a test with no argument). Only a default build compares
# its compiled limits with the defaults documented on the page.
cf_unit_test_executable(test_limits ${CF_TEST_LIB})
if(CF_DEFAULT_LIMITS AND CF_STACK_BUDGET EQUAL 2048)
  target_compile_definitions(test_limits PRIVATE CF_LIMITS_DEFAULT=1)
endif()
add_test(NAME unit.test_limits COMMAND test_limits
                                       ${CF_REPO_ROOT}/docs/Limits.md)
# And test_trusted's: it makes directories, sets their modes and owners,
# and lists them as secrets, which nothing else should see (D-83).
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/trusted)
set_tests_properties(
  unit.test_trusted PROPERTIES WORKING_DIRECTORY
                               ${CMAKE_CURRENT_BINARY_DIR}/trusted)
# Modes, owners and groups are POSIX's.
if(UNIX AND NOT CMAKE_SYSTEM_NAME STREQUAL "WASI")
  target_compile_definitions(test_trusted PRIVATE CF_TEST_POSIX=1)
  target_compile_definitions(test_search_up PRIVATE CF_TEST_POSIX=1)
endif()
# And test_credentials's: it sets $CREDENTIALS_DIRECTORY to a relative
# path, which is only the test's own in a working directory of its own.
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/credentials/cf_creds)
set_tests_properties(
  unit.test_credentials PROPERTIES WORKING_DIRECTORY
                                   ${CMAKE_CURRENT_BINARY_DIR}/credentials)
if(TARGET test_watch)
  set_tests_properties(
    unit.test_watch PROPERTIES WORKING_DIRECTORY
                               ${CMAKE_CURRENT_BINARY_DIR}/watch)
endif()

# A non-ASCII argument, round-tripped. On Windows this is the only test
# of the wide command-line path: ctest starts the process with the
# argument in UTF-16, the CRT's argv holds the active code page's
# approximation of it, and cf_cli_args has to recover the original.
add_test(NAME unit.test_lex.utf8 COMMAND test_lex --utf8 "çğı")

# Response files are opt-in (D-79). The arguments have to be the process's
# real ones, as above, so each case is its own run: a file that is there,
# and one that is not.
add_test(NAME unit.test_lex.rsp COMMAND test_lex --rsp @cf_rsp_args.txt)
add_test(NAME unit.test_lex.rsp_absent COMMAND test_lex --rsp
                                               @cf_rsp_absent.txt)

# A ConfigMap is updated through symbolic links, which only POSIX has.
if(UNIX)
  target_compile_definitions(test_live PRIVATE CF_TEST_SYMLINKS=1)
endif()

# Threads are not in C89. Where they exist the contract in D-14 is
# exercised for real; where they do not, the same test still checks the
# invariants the contract rests on - that a read touches nothing
# mutable, and that the reference count is the only thing that moves.
find_package(Threads QUIET)
if(CMAKE_USE_PTHREADS_INIT AND NOT CF_SINGLE_THREADED)
  target_compile_definitions(test_threads PRIVATE CF_TEST_PTHREADS=1)
  target_link_libraries(test_threads PRIVATE Threads::Threads)
  target_compile_definitions(test_live PRIVATE CF_TEST_PTHREADS=1)
  target_link_libraries(test_live PRIVATE Threads::Threads)
  target_compile_definitions(test_reader PRIVATE CF_TEST_PTHREADS=1)
  target_link_libraries(test_reader PRIVATE Threads::Threads)
endif()

# The fuzzer is the slowest test here and the one most worth running
# under the sanitiser, where a read one byte past the end is a report
# rather than a pass. Given a longer timeout because a future corpus
# will make it slower and a timeout failure reads like a hang: under
# Valgrind on a slow machine it took more than two minutes.
set_tests_properties(unit.test_fuzz PROPERTIES TIMEOUT 600)
