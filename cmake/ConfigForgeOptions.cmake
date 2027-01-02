# Feature selection.
#
# Every format beyond the built-in set is a compile-time option, and so
# is every part of the library a program can do without. Something
# compiled out must fail loudly when it is used, never silently: its
# functions stay, so a program still links, and each one says which
# option it needs. See Design.md, Build-Time Feature Selection.

include("${CMAKE_CURRENT_LIST_DIR}/ConfigForgeProfile.cmake")
# The formats, once: each one's option, its family, and what it reads with.
# PLIST is both of Apple's forms, and goes with the binary family.
set(CF_FORMAT_TABLE
    INI:text:
    JSON:text:
    TOML:text:
    CSV:text:
    JSONL:text:JSON # its lines are JSON
    PROPERTIES:text:
    YAML:text:
    XML:text:
    HTML:text:JSON # a page's scripts are JSON
    HCL:text:
    HOCON:text:
    KDL:text:
    CBOR:binary:
    MSGPACK:binary:
    BSON:binary:
    UBJSON:binary:
    SMILE:binary:
    ION:binary:
    BENCODE:binary:
    AVRO:binary:JSON # a file's schema is JSON
    PROTOBUF:binary:
    THRIFT:binary:JSON # the compiler's JSON is the schema
    FLATBUFFERS:binary:
    CAPNP:binary:
    PLIST:binary:
    TLV:binary:)

# The sources, in the same way (D-343). `all` is those that need nothing from
# outside: what needs a library or another system is asked for by name. Files
# and documents are in every build and are no part to choose.
set(CF_SOURCE_TABLE
    ENV:own:
    CLI:own:
    DIR:own:
    DOTENV:own:
    SECRETS:own:DIR # it lists the directory
    REGISTRY:own:
    SEARCH:own:
    IMAGE:own:
    SQLITE:library:
    PREFERENCES:library:)

# CF_FORMATS (D-342): the whole choice in one list. Empty, each format's own
# option decides. Given, a format that it does not name is off.
set(CF_FORMATS
    ""
    CACHE
      STRING
      "The formats to build, as names and the families text, binary, all or none; empty: each CF_WITH_ option decides"
)
set(CF_SOURCES
    ""
    CACHE
      STRING
      "The sources to build beside files, as names, or all or none; empty: each CF_WITH_ option decides"
)
# What was given by hand in this run, read before the profile and option() give
# each a text of their own.
set(_cf_by_hand "")
foreach(entry TEXT_FORMATS:: BINARY_FORMATS:: ${CF_FORMAT_TABLE}
              ${CF_SOURCE_TABLE})
  string(REGEX REPLACE ":.*" "" name "${entry}")
  get_property(
    _cf_help
    CACHE CF_WITH_${name}
    PROPERTY HELPSTRING)
  if(_cf_help MATCHES "command line")
    list(APPEND _cf_by_hand ${name})
  endif()
endforeach()

cf_profile_load()

# The two families (D-150): OFF leaves out every format of the family,
# whatever its own option says; ON lets each format's option decide. JSON is
# in neither: Report Replay and Doctor read it.
option(
  CF_WITH_TEXT_FORMATS
  "the text formats: INI, TOML, YAML, XML, Java .properties, CSV, JSON Lines, HCL and HOCON"
  ON)
option(CF_WITH_BINARY_FORMATS "the binary formats: CBOR, MessagePack and TLV"
       ON)
option(CF_WITH_INI "the INI codec" ON)
option(CF_WITH_JSON
       "the JSON and JSON5 codec, which Report Replay and Doctor read" ON)
option(CF_WITH_TOML "the TOML codec" ON)
option(CF_WITH_CSV "the CSV and TSV codecs" ON)
option(CF_WITH_JSONL "the JSON Lines codec" ON)
option(CF_WITH_PROPERTIES "the Java .properties reader" ON)
option(CF_WITH_CBOR "the CBOR codec" ON)
option(CF_WITH_MSGPACK "the MessagePack codec" ON)
option(CF_WITH_BSON "the BSON codec" ON)
option(CF_WITH_UBJSON "the UBJSON codec" ON)
option(CF_WITH_SMILE "the SMILE codec" ON)
option(CF_WITH_ION "the ION codec" ON)
option(CF_WITH_BENCODE "the BENCODE codec" ON)
option(CF_WITH_AVRO "the Avro container codec" ON)
option(CF_WITH_PROTOBUF "the Protocol Buffers codec made from a descriptor set"
       ON)
option(CF_WITH_THRIFT "the Thrift codec made from the compiler's JSON" ON)
option(CF_WITH_FLATBUFFERS "the FlatBuffers codec made from a binary schema" ON)
option(CF_WITH_CAPNP
       "Cap'n Proto by its compiled schema, through cf_schema_codec" ON)
option(CF_WITH_HCL "the HCL codec" ON)
option(CF_WITH_HOCON "the HOCON codec" ON)
option(CF_WITH_KDL "the KDL codec" ON)
option(CF_WITH_PLIST "the property list codecs" ON)
option(CF_WITH_TLV "the TLV codecs made from a layout" ON)
option(CF_WITH_COMPOSE "Codecs composed of a base codec and a repair or filter"
       ON)
option(
  CF_WITH_COMPRESS
  "the compression component: the packer and unpacker interfaces and their bounds (backends are options of their own)"
  OFF)
option(CF_WITH_ZLIB
       "gzip through zlib (requires zlib 1.2.13 or later and CF_WITH_COMPRESS)"
       OFF)
option(
  CF_WITH_INFLATE
  "gzip read with no dependency, by a built-in inflate (requires CF_WITH_COMPRESS, and never with CF_WITH_ZLIB)"
  OFF)
option(
  CF_WITH_ZSTD
  "zstd through libzstd (requires zstd 1.5.0 or later and CF_WITH_COMPRESS)"
  OFF)
option(
  CF_WITH_LZMA
  "xz through liblzma (requires liblzma 5.2.0 or later, not 5.6.0 or 5.6.1, and CF_WITH_COMPRESS)"
  OFF)
option(CF_WITH_LZ4
       "lz4 through liblz4 (requires lz4 1.9.4 or later and CF_WITH_COMPRESS)"
       OFF)
option(CF_WITH_PATTERN
       "the schema's pattern, by a bounded regular-expression engine" OFF)
option(CF_WITH_XML "the XML reader" ON)
option(CF_WITH_HTML "the reader of the settings inside an HTML page" ON)
option(CF_WITH_YAML "the YAML codec" ON)
# What a list such as CF_FORMATS says, as the CF_WITH_ options of its table's rows.
# `families` are the words that stand for several rows, `all` beside them, and
# `outside` is the family that `all` leaves to be named.
macro(cf_choose list table what families outside)
  string(REPLACE "," ";" _cf_asked "${${list}}")
  string(TOUPPER "${_cf_asked}" _cf_asked)
  set(_cf_names "")
  set(_cf_wanted "")
  foreach(entry ${${table}})
    string(REPLACE ":" ";" entry "${entry};")
    list(GET entry 0 name)
    list(GET entry 1 family)
    string(TOUPPER "${family}" _cf_family)
    list(APPEND _cf_names ${name})
    if(name IN_LIST _cf_asked
       OR ("${families}" MATCHES "${family}" AND _cf_family IN_LIST _cf_asked)
       OR ("ALL" IN_LIST _cf_asked AND NOT family STREQUAL "${outside}"))
      list(APPEND _cf_wanted ${name})
      list(GET entry 2 needs)
      if(needs)
        list(APPEND _cf_wanted ${needs})
      endif()
    endif()
  endforeach()
  foreach(name ${_cf_asked})
    string(TOLOWER "${name}" _cf_name)
    if(NOT name IN_LIST _cf_names AND NOT " ${families}all, none " MATCHES
                                      " ${_cf_name},? ")
      string(REPLACE ";" " " _cf_names "${_cf_names}")
      string(TOLOWER "${_cf_names}" _cf_names)
      message(FATAL_ERROR "${list}: '${_cf_name}' is no ${what}. They are: "
                          "${_cf_names}; and ${families}all, none")
    endif()
  endforeach()
  list(LENGTH _cf_asked _cf_count)
  if("NONE" IN_LIST _cf_asked AND _cf_count GREATER 1)
    message(FATAL_ERROR "${list}: 'none' stands alone, not in \"${${list}}\"")
  endif()
  foreach(name ${_cf_names})
    set(_cf_on OFF)
    if(name IN_LIST _cf_wanted)
      set(_cf_on ON)
    endif()
    if(name IN_LIST _cf_by_hand
       AND ((CF_WITH_${name} AND NOT _cf_on) OR (_cf_on AND NOT CF_WITH_${name})
           ))
      message(FATAL_ERROR "CF_WITH_${name}=${CF_WITH_${name}} contradicts "
                          "${list}=\"${${list}}\"")
    endif()
    set(CF_WITH_${name} ${_cf_on})
  endforeach()
endmacro()

if(NOT CF_FORMATS STREQUAL "")
  foreach(name TEXT_FORMATS BINARY_FORMATS)
    if(name IN_LIST _cf_by_hand)
      message(
        FATAL_ERROR
          "CF_WITH_${name} and CF_FORMATS are two ways to say one thing: "
          "give one of them")
    endif()
    set(CF_WITH_${name} ON)
  endforeach()
  cf_choose(CF_FORMATS CF_FORMAT_TABLE "format" "text, binary, " "")
endif()
set(_cf_in "")
foreach(entry ${CF_FORMAT_TABLE})
  string(REPLACE ":" ";" entry "${entry};")
  list(GET entry 0 name)
  list(GET entry 1 family)
  list(GET entry 2 needs)
  # JSON is in neither of the two switches: D-150.
  if((family STREQUAL "text"
      AND NOT CF_WITH_TEXT_FORMATS
      AND NOT name STREQUAL "JSON")
     OR (family STREQUAL "binary" AND NOT CF_WITH_BINARY_FORMATS)
     OR (needs AND NOT CF_WITH_${needs}))
    set(CF_WITH_${name} OFF)
  endif()
  if(CF_WITH_${name})
    string(TOLOWER "${name}" name)
    string(APPEND _cf_in " ${name}")
  endif()
endforeach()
if(_cf_in STREQUAL "")
  set(_cf_in " none")
endif()
message(STATUS "formats:${_cf_in}")
option(CF_WITH_SQLITE "SQLite store source (requires sqlite3)" OFF)
option(CF_WITH_PREFERENCES "macOS user defaults source (links CoreFoundation)"
       OFF)
option(CF_WITH_ENV "the environment as a source" ON)
option(CF_WITH_CLI "the command line as a source, and response files" ON)
option(CF_WITH_SECRETS "a directory of secrets and systemd's credentials" ON)
option(CF_WITH_REGISTRY "the Windows Registry source" ON)
option(CF_WITH_SEARCH "a program's files in its platform's places, and up a project" ON)
option(CF_WITH_DIR "the drop-in directory source" ON)
option(CF_WITH_DOTENV "the .env source" ON)
option(CF_WITH_EMIT "cf_emit and every encoder" ON)
option(CF_WITH_DOM "the read-only document tree, cf_dom" ON)
option(CF_WITH_WRITEBACK "Save changes to writable document sources" ON)
# An encoder is necessary for writeback. Do not let an emit-off build
# advertise a feature it cannot provide.
if(NOT CF_WITH_EMIT)
  set(CF_WITH_WRITEBACK OFF)
endif()
option(CF_WITH_DOCEDIT "a document changed in its own bytes, cf_docedit" ON)
# It reads a tree and writes a value: with either part off it is off, and says so.
if(CF_WITH_DOCEDIT AND NOT (CF_WITH_EMIT AND CF_WITH_DOM))
  message(
    STATUS "CF_WITH_DOCEDIT needs CF_WITH_EMIT and CF_WITH_DOM: it is off")
  set(CF_WITH_DOCEDIT OFF)
endif()
option(CF_WITH_SCHEMA "a JSON Schema read as the contract, cf_defset_schema" ON)
if(CF_WITH_SCHEMA AND NOT CF_WITH_JSON)
  set(CF_WITH_SCHEMA OFF) # the JSON reader reads it
endif()
option(CF_WITH_INCLUDE
       "include, import and expressions in a document (CF_EXT_*, .cfx. files)"
       ON)
option(CF_WITH_LIVE "reloading a configuration, cf_live" ON)
option(CF_WITH_MEMBERS
       "a contract for the tables of a list, and for tables a user names" ON)
option(CF_WITH_STREAM
       "documents read a window at a time; without it a stream is read whole"
       ON)
option(CF_WITH_IMAGE "the binary snapshot image" ON)
if(NOT CF_SOURCES STREQUAL "")
  cf_choose(CF_SOURCES CF_SOURCE_TABLE "source" "" "library")
endif()
set(_cf_in " file")
if(CF_NO_STDIO)
  set(_cf_in " document") # given as text or bytes, no file being opened
endif()
foreach(entry ${CF_SOURCE_TABLE})
  string(REGEX REPLACE ":.*" "" name "${entry}")
  if(CF_WITH_${name})
    string(TOLOWER "${name}" name)
    string(APPEND _cf_in " ${name}")
  endif()
endforeach()
message(STATUS "sources:${_cf_in}")
option(CF_WITH_INSITU
       "cf_codec_decode_insitu, JSON and CBOR read in the caller's buffer" ON)
option(CF_WITH_LAZY "a few values of a large JSON or CBOR document, cf_lazy" ON)
option(CF_WITH_IMAGE_SHARE
       "a configuration's image in a sealed read-only shared object" OFF)
option(
  CF_WITH_REPORT
  "the provenance report, Report Replay, the JSON Schema writer - and Doctor"
  ON)
set(CF_PLATFORM
    "auto"
    CACHE STRING "posix, win32, none, or auto")
set_property(
  CACHE CF_PLATFORM
  PROPERTY STRINGS
           auto
           posix
           win32
           none)

# A bare-metal system has no operating system: "auto" is "none" there. WASI
# has a C library with files, so it stays "posix". A normal variable, so the
# cache keeps "auto" (K-11b).
if(CF_PLATFORM STREQUAL "auto" AND CMAKE_SYSTEM_NAME STREQUAL "Generic")
  set(CF_PLATFORM none)
endif()

# The C library that a target with no operating system may not have. Each
# adds a compile definition to every target (lib/platform/CMakeLists.txt).
option(CF_NO_STDIO "no stdio.h: files cannot be opened" OFF)
option(
  CF_NO_STDLIB
  "no stdlib.h: no default allocator; every call takes an arena or an allocator"
  OFF)
if((CF_NO_STDIO OR CF_NO_STDLIB) AND NOT CF_PLATFORM STREQUAL "none")
  message(FATAL_ERROR "CF_NO_STDIO and CF_NO_STDLIB need CF_PLATFORM=none")
endif()

option(CF_WITH_REAL "floating point and its exact formatter" ON)
option(CF_WITH_CXX "C++03 wrapper header" ON)
# The kqueue change handle on Linux, through libkqueue: how the macOS and
# BSD implementation is compiled and run by a machine that is neither.
# A test build. Nothing needs it on a BSD, where kqueue is the default.
option(CF_WAKE_KQUEUE "Use kqueue for the change handle (libkqueue on Linux)"
       OFF)

# Limits and the stack budget (D-37). Every limit is a fixed buffer, so
# every limit is stack; which way to trade is the builder's decision, and
# the build measures the result against CF_STACK_BUDGET rather than
# asserting a number of its own. cf_build_options.h says what each costs.
set(CF_KEY_MAX
    256
    CACHE STRING "Longest key in bytes, terminator included (32-65535)")
set(CF_MESSAGE_MAX
    256
    CACHE STRING "Longest error message in bytes (64-65535)")
set(CF_PATH_MAX
    512
    CACHE STRING "Longest file path in bytes (64-65535)")
set(CF_MAX_DEPTH
    32
    CACHE STRING "Deepest nesting a document may have (4-1024)")
# The read window of a streaming reader (D-173): how far it looks back
# and ahead over a cf_feed. A value or a look-back past it is refused.
set(CF_STREAM_WINDOW
    4096
    CACHE STRING "Bytes a streaming reader looks back and ahead (256-1048576)")
set(CF_STACK_BUDGET
    2048
    CACHE
      STRING
      "Largest stack frame a library function may have, in bytes; 0 = unchecked"
)

foreach(
  lim
  CF_KEY_MAX:32:65535
  CF_MESSAGE_MAX:64:65535
  CF_PATH_MAX:64:65535
  CF_MAX_DEPTH:4:1024
  CF_STREAM_WINDOW:256:1048576
  CF_STACK_BUDGET:0:1048576)
  string(REPLACE ":" ";" lim "${lim}")
  list(GET lim 0 name)
  list(GET lim 1 lo)
  list(GET lim 2 hi)
  if(NOT "${${name}}" MATCHES "^[0-9]+$"
     OR ${name} LESS ${lo}
     OR ${name} GREATER ${hi})
    message(
      FATAL_ERROR "${name}=${${name}}: must be a number from ${lo} to ${hi}")
  endif()
endforeach()

# Whether the limits are the ones this project's own code - tests,
# Doctor, examples - is written and checked against.
if(CF_KEY_MAX EQUAL 256
   AND CF_MESSAGE_MAX EQUAL 256
   AND CF_PATH_MAX EQUAL 512
   AND CF_MAX_DEPTH EQUAL 32)
  set(CF_DEFAULT_LIMITS ON)
else()
  set(CF_DEFAULT_LIMITS OFF)
endif()

option(CF_SINGLE_THREADED "Compile out all synchronisation" OFF)
option(CF_FORCE_PORTABLE "Disable every opportunistic upgrade" OFF)
option(CF_FIXED_LIMITS "Refuse the dynamic sizing modes (cf_builder_sizing)"
       OFF)

# Every CF_WITH_* option, once. Everything that turns the options into
# something - definitions, the generated header, the SBOM - reads this
# list, so a new option is added here and nowhere else.
set(CF_FEATURES
    INI
    JSON
    TOML
    PROPERTIES
    CSV
    JSONL
    CBOR
    MSGPACK
    BSON
    UBJSON
    SMILE
    ION
    BENCODE
    AVRO
    PROTOBUF
    THRIFT
    FLATBUFFERS
    CAPNP
    HCL
    HOCON
    KDL
    PLIST
    TLV
    COMPOSE
    COMPRESS
    ZLIB
    INFLATE
    ZSTD
    LZMA
    LZ4
    PATTERN
    XML
    HTML
    YAML
    SQLITE
    REAL
    ENV
    CLI
    SECRETS
    REGISTRY
    SEARCH
    DIR
    DOTENV
    EMIT
    DOM
    WRITEBACK
    DOCEDIT
    SCHEMA
    INCLUDE
    LIVE
    MEMBERS
    STREAM
    IMAGE
    INSITU
    LAZY
    IMAGE_SHARE
    REPORT
    PREFERENCES)

# Off in a project that takes this one in (the top CMakeLists.txt, D-344).
if(NOT DEFINED CF_BY_ITSELF)
  set(CF_BY_ITSELF ON)
endif()
option(CF_BUILD_TESTING "Build the test suite" ${CF_BY_ITSELF})
option(CF_BUILD_EXAMPLES "Build the examples" ${CF_BY_ITSELF})
option(
  CF_RUST
  "Run the Rust binding's examples (needs cargo, which builds the crate itself)"
  OFF)
option(
  CF_GO
  "Run the Go binding's tests and example (needs go, which compiles the library itself)"
  OFF)
option(CF_ENABLE_GATES "Run conformance and symbol gates in CI" ${CF_BY_ITSELF})

# The definitions as a list of -D flags, for the places that compile by
# hand rather than through a target: the differential amalgamation check
# has to build both halves with the same options, or it is comparing two
# different libraries rather than two builds of one.
set(_CF_OPTION_DEFS "")
foreach(f ${CF_FEATURES})
  if(CF_WITH_${f})
    list(APPEND _CF_OPTION_DEFS "-DCF_WITH_${f}=1")
  else()
    list(APPEND _CF_OPTION_DEFS "-DCF_WITH_${f}=0")
  endif()
endforeach()
foreach(
  lim
  CF_KEY_MAX
  CF_MESSAGE_MAX
  CF_PATH_MAX
  CF_MAX_DEPTH
  CF_STREAM_WINDOW)
  list(APPEND _CF_OPTION_DEFS "-D${lim}=${${lim}}")
endforeach()
if(CF_FORCE_PORTABLE)
  # Every upgrade off includes the atomic builtins, and a build without
  # atomics is single-threaded or not built (cf_port.h): say so here,
  # where the option is, rather than as an #error in the first file.
  if(NOT CF_SINGLE_THREADED)
    message(FATAL_ERROR "CF_FORCE_PORTABLE turns the atomic builtins off, "
                        "so it needs CF_SINGLE_THREADED=ON")
  endif()
  list(APPEND _CF_OPTION_DEFS "-DCF_FORCE_PORTABLE=1")
endif()
if(CF_SINGLE_THREADED)
  list(APPEND _CF_OPTION_DEFS "-DCF_SINGLE_THREADED=1")
endif()
if(CF_FIXED_LIMITS)
  list(APPEND _CF_OPTION_DEFS "-DCF_FIXED_LIMITS=1")
endif()
string(REPLACE ";" "|" _CF_OPTION_DEFS "${_CF_OPTION_DEFS}")

# Generate the header that records which features this build has, and
# put it ahead of the source tree's copy. The source copy holds defaults
# behind #ifndef guards for someone compiling the sources themselves;
# this one states facts about a library that is already compiled, so a
# consumer cannot disagree with it by accident.
#
# ~~~
# configforge_generate_options(<target>)
# ~~~
function(configforge_generate_options tgt)
  set(CF_OPT_PROFILE "${CF_BUILD_PROFILE_NAME}")
  foreach(f ${CF_FEATURES})
    if(CF_WITH_${f})
      set(CF_OPT_${f} 1)
    else()
      set(CF_OPT_${f} 0)
    endif()
  endforeach()

  # Whether this build is a shared library is a fact about it, like the
  # formats: a consumer of the installed DLL needs dllimport, and gets it
  # from the header rather than from remembering a -D.
  if(BUILD_SHARED_LIBS)
    set(CF_OPT_SHARED 1)
  else()
    set(CF_OPT_SHARED 0)
  endif()

  if(CF_FIXED_LIMITS)
    set(CF_OPT_FIXED_LIMITS 1)
  else()
    set(CF_OPT_FIXED_LIMITS 0)
  endif()

  set(CF_OPT_THREADING "/* threads: the atomics of the compiler */")
  if(CF_SINGLE_THREADED)
    set(CF_OPT_THREADING
        "#ifndef CF_SINGLE_THREADED\n#define CF_SINGLE_THREADED 1\n#endif")
  endif()
  if(CF_FORCE_PORTABLE)
    string(APPEND CF_OPT_THREADING
           "\n#ifndef CF_FORCE_PORTABLE\n#define CF_FORCE_PORTABLE 1\n#endif")
  endif()

  set(gen_root "${CF_BUILD_ROOT}/generated")
  if(DEFINED CF_GENERATED_DIR)
    set(gen_root "${CF_GENERATED_DIR}")
  endif()
  set(gen "${gen_root}/configforge")
  configure_file("${CF_REPO_ROOT}/cmake/templates/cf_build_options.h.in"
                 "${gen}/cf_build_options.h" @ONLY)

  # Ahead of the source include directory, so the generated file wins
  # inside this build; consumers get the installed copy, which is this
  # one.
  target_include_directories(${tgt} BEFORE
                             PUBLIC $<BUILD_INTERFACE:${gen_root}>)
endfunction()

# Turn the CF_WITH_* options into compile definitions on a target.
#
# ~~~
# configforge_apply_options(<target> [PUBLIC|PRIVATE])
# ~~~
function(configforge_apply_options tgt)
  set(scope PUBLIC)
  if(ARGC GREATER 1)
    set(scope "${ARGV1}")
  endif()
  foreach(f ${CF_FEATURES})
    if(CF_WITH_${f})
      target_compile_definitions(${tgt} ${scope} CF_WITH_${f}=1)
    else()
      target_compile_definitions(${tgt} ${scope} CF_WITH_${f}=0)
    endif()
  endforeach()
  foreach(
    lim
    CF_KEY_MAX
    CF_MESSAGE_MAX
    CF_PATH_MAX
    CF_MAX_DEPTH
    CF_STREAM_WINDOW)
    target_compile_definitions(${tgt} ${scope} ${lim}=${${lim}})
  endforeach()

  if(CF_SINGLE_THREADED)
    target_compile_definitions(${tgt} ${scope} CF_SINGLE_THREADED=1)
  endif()
  if(CF_FORCE_PORTABLE)
    target_compile_definitions(${tgt} ${scope} CF_FORCE_PORTABLE=1)
  endif()
  if(CF_FIXED_LIMITS)
    target_compile_definitions(${tgt} ${scope} CF_FIXED_LIMITS=1)
  endif()
endfunction()
