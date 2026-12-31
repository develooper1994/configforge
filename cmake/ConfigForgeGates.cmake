# Architectural gates.
#
# These are the checks that keep the specification's claims true. A
# claim that is not checked by the build is a claim that decays.

# configforge_add_consumer_gates(): the C23 proof (tests/consumer), apart from
# configforge_add_gates, which is as long as a function here may be.
function(configforge_add_consumer_gates)
  if(NOT CF_ENABLE_GATES)
    return()
  endif()
  add_test(
    NAME consumer.nodiscard
    COMMAND
      ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR} -DBIN=${CMAKE_BINARY_DIR}
      -DCC=${CMAKE_C_COMPILER} -DCC_ID=${CMAKE_C_COMPILER_ID}
      "-DSYSROOT=${CMAKE_SYSROOT}" -P
      ${CMAKE_SOURCE_DIR}/cmake/gates/ConsumerNodiscard.cmake)
endfunction()

# Register the architectural gates as tests. See the README.
#
# The gate scripts live in cmake/gates because they are *run* by ctest,
# while the modules beside this file are *included* by CMakeLists. Two
# different kinds of file sharing one directory is how a directory stops
# telling you anything.
#
# ~~~
# configforge_add_gates(<target>)
# ~~~
function(configforge_add_gates tgt)
  if(NOT CF_ENABLE_GATES)
    return()
  endif()

  # Every option and limit, for the gates that compile the library a
  # second way and have to compile the same one: see GateAmalgamation.
  string(REPLACE ";" "|" features "${CF_FEATURES}")
  set(options
      "-DFEATURES=${features}"
      "-DWERROR=$<BOOL:${CF_WERROR}>"
      "-DSINGLE=$<BOOL:${CF_SINGLE_THREADED}>"
      "-DPORTABLE=$<BOOL:${CF_FORCE_PORTABLE}>"
      "-DPLATFORM=${CF_PLATFORM}"
      "-DNO_STDIO=$<BOOL:${CF_NO_STDIO}>"
      "-DNO_STDLIB=$<BOOL:${CF_NO_STDLIB}>")
  foreach(f ${CF_FEATURES})
    list(APPEND options "-DO_${f}=$<BOOL:${CF_WITH_${f}}>")
  endforeach()
  foreach(
    lim
    CF_KEY_MAX
    CF_MESSAGE_MAX
    CF_PATH_MAX
    CF_MAX_DEPTH
    CF_STREAM_WINDOW)
    list(APPEND options "-DL_${lim}=${${lim}}")
  endforeach()
  if(CF_WITH_YAML)
    list(
      APPEND
      options
      "-DYAML_INC=${CF_YAML_INCLUDE_DIR}"
      "-DYAML_LIB=${CF_YAML_LIBRARY}"
      "-DYAML_FY=${_CF_YAML_LIBFYAML}"
      "-DYAML_LY=${_CF_YAML_LIBYAML}"
      "-DYAML_FY_MIN=${_CF_FYAML_MIN}")
  endif()
  if(CF_WITH_ZLIB)
    list(APPEND options "-DZLIB_INC=${CF_ZLIB_INCLUDE_DIR}"
         "-DZLIB_LIB=${CF_ZLIB_LIBRARY}")
  endif()
  if(CF_WITH_ZSTD)
    list(APPEND options "-DZSTD_INC=${CF_ZSTD_INCLUDE_DIR}"
         "-DZSTD_LIB=${CF_ZSTD_LIBRARY}")
  endif()
  foreach(method LZMA LZ4)
    if(CF_WITH_${method})
      list(APPEND options "-D${method}_INC=${CF_${method}_INCLUDE_DIR}"
           "-D${method}_LIB=${CF_${method}_LIBRARY}")
    endif()
  endforeach()
  if(CF_WITH_SQLITE)
    list(APPEND options "-DSQLITE_INC=${CF_SQLITE_INCLUDE_DIR}"
         "-DSQLITE_LIB=${CF_SQLITE_LIBRARY}")
  endif()
  # macOS's user defaults link CoreFoundation. One argument, the linker's
  # own spelling: "-framework CoreFoundation" is two, and a list passed
  # through a -D of its own arrives split.
  set(prefs_lib "")
  if(APPLE AND CF_WITH_PREFERENCES)
    set(prefs_lib "-Wl,-framework,CoreFoundation")
    list(APPEND options "-DPREFS_LIB=${prefs_lib}")
  endif()

  # 1. The header version and the project version agree.
  add_test(
    NAME gate.version
    COMMAND
      ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR}
      -DPROJECT_VER=${PROJECT_VERSION} -P
      ${CMAKE_SOURCE_DIR}/cmake/gates/GateVersion.cmake)

  # 2. The core may not reach into sources, platform or serialize.
  add_test(
    NAME gate.layering
    COMMAND
      ${CMAKE_COMMAND} -DLIB=${CMAKE_SOURCE_DIR}/lib
      -DLAYERS=${CMAKE_BINARY_DIR}/layers.cmake -P
      ${CMAKE_SOURCE_DIR}/cmake/gates/GateLayering.cmake)

  # The table of the helpers the readers write again (docs/Layout.md) is the
  # one helpers.py writes from the Codemap and helpers.txt (X-18, D-150).
  add_test(NAME gate.helpers
           COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR} -P
                   ${CMAKE_SOURCE_DIR}/cmake/gates/GateHelpers.cmake)

  # 2. Feature detection macros may appear only in the portability layer:
  #    gate.semgrep (cf-detect-compiler, cf-detect-platform; ConfigForgeFormat).

  # The dependency page names everything the build looks for, and the
  # generated SBOM is a valid document about this build. Neither needs
  # a compiler, so both run everywhere.
  # Every tracked text file is text: no NUL byte from a lost backslash,
  # no carriage return from a Windows writer.
  add_test(NAME gate.text
           COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR} -P
                   ${CMAKE_SOURCE_DIR}/cmake/gates/GateText.cmake)
  # Every download is listed with how it is held, and every workflow's
  # top-level token is read-only (scripts/check/fetches.py, permissions.py).
  # Every public function whose result reports a failure is CF_NODISCARD
  # (scripts/check/nodiscard.py).
  # Every public load or write function has an allocation sweep or an excuse
  # (scripts/check/oom.py, lib/config/tests/oom_paths.txt).
  # Every public options struct has size first and an _init function, and
  # every CF_MAX_* macro says where its limit went (scripts/check/options.py).
  # Every platform function and query has a row and a definition on each
  # platform (scripts/check/platforms.py, docs/platforms.txt).
  # Every code block of docs/start/ is a tested example's text
  # (scripts/check/start.py, D-160).
  # The rest read only the tree: each is cmake/gates/Gate<Name>.cmake.
  foreach(
    gate
    Fetches
    Nodiscard
    Oom
    Options
    Platforms
    Permissions
    Index
    Decisions
    Start
    Dependencies)
    string(TOLOWER "${gate}" lower)
    add_test(NAME gate.${lower}
             COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR} -P
                     ${CMAKE_SOURCE_DIR}/cmake/gates/Gate${gate}.cmake)
  endforeach()
  # What the release workflow may do at a registry (M-22, D-183).
  add_test(
    NAME gate.publish
    COMMAND
      ${CMAKE_COMMAND}
      -DWORKFLOW=${CMAKE_SOURCE_DIR}/.github/workflows/release.yml -P
      ${CMAKE_SOURCE_DIR}/tests/publish/check_publish.cmake)
  find_package(
    Python3
    COMPONENTS Interpreter
    QUIET)
  if(Python3_Interpreter_FOUND)
    add_test(NAME gate.scorecard COMMAND "${Python3_EXECUTABLE}" -m unittest
                                         scripts/work/test_scorecard.py)
    set_tests_properties(gate.scorecard PROPERTIES WORKING_DIRECTORY
                                                   "${CMAKE_SOURCE_DIR}")
    # The registries' recipes name one release and one archive, and the
    # script that writes them does (M-27, M-28, D-263).
    add_test(NAME gate.packaging
             COMMAND ${Python3_EXECUTABLE}
                     ${CMAKE_SOURCE_DIR}/scripts/release/test_packaging.py)
    # Each call of cf_fmt and of what is built on it gives as many arguments as
    # its text takes: %S and %I are this library's, so no compiler looks. Where
    # the compiler is GCC or Clang it reads a copy in printf's conversions, for
    # the arguments' types.
    set(fmt_types "")
    if(CMAKE_C_COMPILER_ID MATCHES "^(GNU|Clang|AppleClang)$"
       AND CMAKE_GENERATOR MATCHES "Ninja|Makefiles"
       AND NOT WIN32)
      set(fmt_types --types ${CMAKE_BINARY_DIR})
    endif()
    add_test(
      NAME gate.fmt
      COMMAND ${Python3_EXECUTABLE} scripts/check/formats_args.py ${fmt_types}
      WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    add_test(
      NAME bench.page
      COMMAND ${Python3_EXECUTABLE} -m unittest scripts/bench/test_page.py
      WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    # The comparator uses only Python fixtures, not a benchmark executable.
    add_test(
      NAME bench.lead
      COMMAND ${Python3_EXECUTABLE} -m unittest scripts/bench/test_lead.py
      WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    # The list of the documents that are hard to read fast: bench/hard.json.
    add_test(
      NAME bench.hard
      COMMAND ${Python3_EXECUTABLE} -m unittest scripts/bench/test_hard.py
      WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    # Compression coverage and byte counts; no external tools are needed here.
    add_test(
      NAME bench.compress_sizes
      COMMAND ${Python3_EXECUTABLE} -m unittest scripts/bench/test_compress_sizes.py
      WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    # libconfig's converter and the choice of what run.py converts (L-15b).
    add_test(
      NAME bench.libconfig
      COMMAND ${Python3_EXECUTABLE} -m unittest scripts/bench/test_json_to_libconfig.py
      WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    # docs/Performance.md's "Lead lines" block is what scripts/bench/lead.py writes from
    # bench/lead.json (P-12, D-168). On every system: the card's ACCEPT runs
    # it on Windows too.
    add_test(NAME gate.readmelead
             COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR} -P
                     ${CMAKE_SOURCE_DIR}/cmake/gates/GateReadmelead.cmake)
    add_test(
      NAME bench.profdiff
      COMMAND ${Python3_EXECUTABLE} -m unittest scripts/bench/test_profdiff.py
      WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    add_test(
      NAME bench.accepts
      COMMAND ${Python3_EXECUTABLE} -m unittest scripts/bench/test_accepts.py
      WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    add_test(
      NAME bench.counters
      COMMAND ${Python3_EXECUTABLE} -m unittest scripts/bench/test_counters.py
      WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    add_test(
      NAME bench.scaling
      COMMAND ${Python3_EXECUTABLE} -m unittest scripts/bench/test_scaling.py
      WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    # The query comparison refuses a figure whose rows differ (Y-46).
    add_test(
      NAME bench.query_cost
      COMMAND ${Python3_EXECUTABLE} -m unittest
              scripts/bench/test_query_cost.py
      WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    # The survey table in docs/Performance.md keeps its form: eight cells, a
    # baseline cell or "-", one verdict from D-166's list (P-10).
    add_test(
      NAME bench.survey
      COMMAND ${Python3_EXECUTABLE} -m unittest scripts/bench/test_survey.py
      WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
  endif()

  # Every public function states a guarantee, and the Signal: safe and
  # Alloc: none lines hold against the compiler's call data under the build
  # directory (scripts/check/guarantees.py).
  add_test(
    NAME gate.guarantees
    COMMAND
      ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR} -DBIN=${CMAKE_BINARY_DIR} -P
      ${CMAKE_SOURCE_DIR}/cmake/gates/GateGuarantees.cmake)
  # OSS-Fuzz's project files agree with ClusterFuzzLite's build (M-18).
  add_test(NAME gate.ossfuzz
           COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR} -P
                   ${CMAKE_SOURCE_DIR}/tests/fuzz/check_ossfuzz.cmake)
  # The API reference is the headers' comments, regenerated and compared.
  add_test(
    NAME gate.apiref
    COMMAND
      ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR} -DBIN=${CMAKE_BINARY_DIR} -P
      ${CMAKE_SOURCE_DIR}/cmake/gates/GateApiref.cmake)
  add_test(
    NAME gate.codemap
    COMMAND
      ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR} -DBIN=${CMAKE_BINARY_DIR} -P
      ${CMAKE_SOURCE_DIR}/cmake/gates/GateCodemap.cmake)
  add_test(
    NAME gate.limits
    COMMAND
      ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR} -DBIN=${CMAKE_BINARY_DIR} -P
      ${CMAKE_SOURCE_DIR}/cmake/gates/GateLimits.cmake)
  add_test(
    NAME gate.weaknesses
    COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR} -P
            ${CMAKE_SOURCE_DIR}/cmake/gates/GateWeaknesses.cmake)
  # The MISRA matrix is the record and the rule list, regenerated (D-152).
  add_test(
    NAME gate.misramatrix
    COMMAND
      ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR} -DBIN=${CMAKE_BINARY_DIR} -P
      ${CMAKE_SOURCE_DIR}/cmake/gates/GateMisraMatrix.cmake)
  # Only a build with the default test surface can check default-test names.
  cf_profile_parse("${CMAKE_SOURCE_DIR}/cmake/profiles/default.cmake"
                   trace_default)
  set(trace_ready TRUE)
  foreach(feature IN LISTS trace_default_NAMES)
    if(feature MATCHES "^CF_WITH_"
       AND trace_default_${feature}
       AND NOT ${feature})
      set(trace_ready FALSE)
    endif()
  endforeach()
  if(trace_ready
     AND CF_BUILD_TESTING
     AND CF_BUILD_TOOLS
     AND TARGET configforge_front
     AND NOT CF_NO_STDIO
     AND NOT CF_NO_STDLIB
     AND NOT CMAKE_CROSSCOMPILING)
    # Match the registration predicates, not the CTest inventory: a test
    # accidentally removed on an applicable lane must still fail the gate.
    set(trace_scopes "")
    if(NOT MSVC)
      list(APPEND trace_scopes non-msvc)
      if(UNIX)
        list(APPEND trace_scopes non-msvc-unix)
      endif()
    endif()
    if(NOT MSVC AND CMAKE_C_COMPILER_ID MATCHES "^(GNU|Clang|AppleClang)$")
      list(APPEND trace_scopes native-gnu-warnings)
    endif()
    if(BUILD_SHARED_LIBS
       AND CF_WITH_INI
       AND Python3_Interpreter_FOUND)
      list(APPEND trace_scopes shared-python-ini)
    endif()
    find_program(DOTNET_EXE dotnet)
    if(BUILD_SHARED_LIBS
       AND DOTNET_EXE
       AND CF_WITH_JSON
       AND NOT CF_SINGLE_THREADED)
      list(APPEND trace_scopes shared-dotnet)
    endif()
    if("c_std_11" IN_LIST CMAKE_C_COMPILE_FEATURES AND NOT CF_FORCE_PORTABLE)
      list(APPEND trace_scopes c-eleven-nonportable)
    endif()
    if(CF_WITH_CXX AND "cxx_std_11" IN_LIST CMAKE_CXX_COMPILE_FEATURES)
      list(APPEND trace_scopes cxx-eleven)
    endif()
    if(CF_TEST_PROPERTIES_JAVA)
      list(APPEND trace_scopes properties-java)
    endif()
    # doctor.pull and doctor.pull.tcp: with JSON and reports, on Unix and on
    # Windows (tests/doctor/CMakeLists.txt registers them there).
    if((UNIX OR WIN32)
       AND CF_WITH_JSON
       AND CF_WITH_REPORT)
      list(APPEND trace_scopes doctor-report)
    endif()
    if(TARGET configforge_codec
       AND CF_WITH_SQLITE
       AND CF_WITH_EMIT
       AND CF_WITH_JSON)
      list(APPEND trace_scopes sqlite)
    endif()
    # The query engine can use SQLite even if the SDK store is disabled.
    if(TARGET configforge_query)
      list(APPEND trace_scopes query-sqlite)
      if(CF_WITH_PQ)
        list(APPEND trace_scopes postgres)
      endif()
    endif()
    # lib/compress is built, and its test registered, only when asked (D-221).
    if(CF_WITH_COMPRESS)
      list(APPEND trace_scopes compress)
    endif()
    # gate.cwe, below.
    if(UNIX)
      list(APPEND trace_scopes unix)
    endif()
    # tests/doctor searches CF_BASH during add_subdirectory(tests).
    if(CMAKE_HOST_UNIX AND CF_BASH)
      list(APPEND trace_scopes unix-bash)
    endif()
    string(REPLACE ";" "," trace_scopes "${trace_scopes}")
    add_test(
      NAME gate.trace
      COMMAND
        ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR} -DBIN=${CMAKE_BINARY_DIR}
        -DCONFIG=$<CONFIG> "-DTRACE_SCOPES=${trace_scopes}" -P
        ${CMAKE_SOURCE_DIR}/cmake/gates/GateTrace.cmake)
    # The safety manual cites tests of the default surface, as the trace does.
    add_test(
      NAME gate.manual
      COMMAND
        ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR} -DBIN=${CMAKE_BINARY_DIR}
        -DCONFIG=$<CONFIG> -P ${CMAKE_SOURCE_DIR}/cmake/gates/GateManual.cmake)
    # The CWE table names tests of the default surface too (D-253), one of
    # them gate.symbols, which only a Unix build has.
    if(UNIX)
      add_test(
        NAME gate.cwe
        COMMAND
          ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR} -DBIN=${CMAKE_BINARY_DIR}
          -DCONFIG=$<CONFIG> -P ${CMAKE_SOURCE_DIR}/cmake/gates/GateCwe.cmake)
    endif()
  endif()
  # The CERT C matrix is its list, regenerated, and its clang-tidy cells are
  # checks that .clang-tidy leaves on (D-236).
  add_test(
    NAME gate.cert
    COMMAND
      ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR} -DBIN=${CMAKE_BINARY_DIR} -P
      ${CMAKE_SOURCE_DIR}/cmake/gates/GateCert.cmake)
  # The symbol list is the public interface: against the headers
  # everywhere, and against the built library where nm can read it. A DLL
  # is read through its import library, the linker file: nm reads no
  # export table, and an import library names exactly what is exported.
  add_test(
    NAME gate.abi
    COMMAND
      ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR}
      -DLIB=$<TARGET_LINKER_FILE:${tgt}> -DWITH_REAL=${CF_WITH_REAL}
      -DWITH_COMPRESS=${CF_WITH_COMPRESS} -P
      ${CMAKE_SOURCE_DIR}/cmake/gates/GateAbi.cmake)
  # The serialization library's own list (D-90): its promised functions,
  # every one of them libconfigforge's too, and what its library defines.
  add_test(
    NAME gate.abi.serialize
    COMMAND
      ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR} -DPART=serialize
      -DLIB=$<TARGET_LINKER_FILE:configforge_serialize>
      -DWITH_REAL=${CF_WITH_REAL}
      -DWITH_COMPRESS=${CF_WITH_COMPRESS} -P
      ${CMAKE_SOURCE_DIR}/cmake/gates/GateAbi.cmake)
  add_test(
    NAME gate.sbom
    COMMAND
      ${CMAKE_COMMAND} -DSBOM=${CMAKE_BINARY_DIR}/configforge.spdx.json
      -DPROJECT_VER=${PROJECT_VERSION} -P
      ${CMAKE_SOURCE_DIR}/cmake/gates/GateSbom.cmake)

  add_test(
    NAME gate.matrix
    COMMAND
      ${CMAKE_COMMAND} "-DSRC=${CMAKE_SOURCE_DIR}" "-DBIN=${CMAKE_BINARY_DIR}"
      -P ${CMAKE_SOURCE_DIR}/cmake/gates/GateMatrix.cmake)

  add_test(NAME gate.profiles
           COMMAND ${CMAKE_COMMAND} "-DSRC=${CMAKE_SOURCE_DIR}" -P
                   ${CMAKE_SOURCE_DIR}/cmake/gates/GateProfiles.cmake)

  # The libraries' own sources run through cppcheck in the analyze build.
  add_test(NAME gate.cppcheck
           COMMAND ${CMAKE_COMMAND} "-DSRC=${CMAKE_SOURCE_DIR}" -P
                   ${CMAKE_SOURCE_DIR}/cmake/gates/GateCppcheck.cmake)

  # The rest drive the compiler with a GCC-style command line, which
  # MSVC rejects at the first flag - and it has no C89 mode to ask for
  # in any case (see ConfigForgeCompiler.cmake). They are about the
  # sources rather than the compiler, so the GCC and Clang jobs answer
  # them for every platform; on MSVC the library and every test are
  # still built at /W4 /WX, which is the check this compiler can give.
  # Registering them anyway would make the Windows suite fail on a
  # command line rather than on anything in the code.
  if(MSVC)
    return()
  endif()

  add_test(
    NAME gate.cversion
    COMMAND
      ${CMAKE_COMMAND} "-DSRC=${CMAKE_SOURCE_DIR}"
      "-DLIST=${CMAKE_BINARY_DIR}/cf_cversion.txt"
      "-DCOMPDB=${CMAKE_BINARY_DIR}/compile_commands.json"
      "-DC89_ONLY=$<BOOL:${CF_C89_ONLY}>" -P
      ${CMAKE_SOURCE_DIR}/cmake/gates/GateCVersion.cmake)

  # 3. Every public header compiles standalone as C89.
  add_test(
    NAME gate.headers
    COMMAND
      ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR} -DBIN=${CMAKE_BINARY_DIR}
      -DCC=${CMAKE_C_COMPILER} -DCXX=${CMAKE_CXX_COMPILER} -P
      ${CMAKE_SOURCE_DIR}/cmake/gates/GateHeaders.cmake)

  # 4. The amalgamation builds and runs.
  add_test(
    NAME gate.amalgamation
    COMMAND
      ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR} -DBIN=${CMAKE_BINARY_DIR}
      -DCC=${CMAKE_C_COMPILER} -DLIB=$<TARGET_FILE:${tgt}>
      "-DSYSROOT=${CMAKE_SYSROOT}" "-DWINDOWS=${WIN32}"
      "-DEMULATOR=${CMAKE_CROSSCOMPILING_EMULATOR}"
      -DSANITIZE=${CF_INSTRUMENTED} ${options} -P
      ${CMAKE_SOURCE_DIR}/cmake/gates/GateAmalgamation.cmake)

  # 5. No locale-sensitive C library function may be referenced, and
  #    every exported symbol must carry the cf_ prefix.
  if(UNIX)
    include(GNUInstallDirs)
    add_test(
      NAME gate.install
      COMMAND
        ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR} -DBIN=${CMAKE_BINARY_DIR}
        -DCC=${CMAKE_C_COMPILER} -DWITH_CXX=${CF_WITH_CXX}
        "-DCROSS=${CMAKE_CROSSCOMPILING}" "-DCXX=${CMAKE_CXX_COMPILER}"
        "-DTOOLCHAIN=${CMAKE_TOOLCHAIN_FILE}" "-DSYSROOT=${CMAKE_SYSROOT}"
        "-DSYSROOT_COMPILE=${CMAKE_SYSROOT_COMPILE}"
        "-DSYSROOT_LINK=${CMAKE_SYSROOT_LINK}" "-DC_FLAGS=${CMAKE_C_FLAGS}"
        "-DCXX_FLAGS=${CMAKE_CXX_FLAGS}"
        "-DLINK_FLAGS=${CMAKE_EXE_LINKER_FLAGS}"
        "-DEMULATOR=${CMAKE_CROSSCOMPILING_EMULATOR}"
        "-DINSTALL_LIBDIR=${CMAKE_INSTALL_LIBDIR}"
        -DSANITIZE=${CF_INSTRUMENTED} -DEXPECT_REAL=$<BOOL:${CF_WITH_REAL}>
        -DEXPECT_JSON=$<BOOL:${CF_WITH_JSON}> -DYAML_LIB=${CF_YAML_LIBRARY}
        -DSQLITE_LIB=${CF_SQLITE_LIBRARY}
        -DZLIB_LIB=${CF_ZLIB_LIBRARY} -DZSTD_LIB=${CF_ZSTD_LIBRARY}
        -DLZMA_LIB=${CF_LZMA_LIBRARY} -DLZ4_LIB=${CF_LZ4_LIBRARY}
        -DPREFS_LIB=${prefs_lib} -DWERROR=$<BOOL:${CF_WERROR}> -P
        ${CMAKE_SOURCE_DIR}/cmake/gates/GateInstall.cmake)

    add_test(NAME gate.formats
             COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR} -P
                     ${CMAKE_SOURCE_DIR}/cmake/gates/GateFormats.cmake)

    # docs/Performance.md's static block is what scripts/bench/page.py writes
    # (P-1b, D-111). Unix only, like gate.formats, and skipped when there is no
    # Python.
    add_test(NAME gate.perfpage
             COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR} -P
                     ${CMAKE_SOURCE_DIR}/cmake/gates/GatePerfpage.cmake)

    add_test(
      NAME gate.interface
      COMMAND
        ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR} -DBIN=${CMAKE_BINARY_DIR}
        -DCC=${CMAKE_C_COMPILER} -P
        ${CMAKE_SOURCE_DIR}/cmake/gates/GateInterface.cmake)

    add_test(
      NAME gate.symbols
      COMMAND
        ${CMAKE_COMMAND} -DLIB=$<TARGET_FILE:${tgt}>
        -DSANITIZE=${CF_INSTRUMENTED} -DCOMPILER=${CMAKE_C_COMPILER_ID} -P
        ${CMAKE_SOURCE_DIR}/cmake/gates/GateSymbols.cmake)
  endif()

  # cppcheck's MISRA C:2012 addon over the sources the misra profile builds,
  # against docs/compliance/deviations.txt (N-19, D-112). Only there: the
  # profile's own compile database is what is analysed. The compiler's
  # macros go through -D joined with '|', as the features do.
  if(CF_BUILD_PROFILE_NAME STREQUAL "misra")
    cf_cppcheck_compiler_defines(misra_defines)
    string(REPLACE ";" "|" misra_defines "${misra_defines}")
    add_test(
      NAME gate.misra
      COMMAND
        ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR} -DBIN=${CMAKE_BINARY_DIR}
        "-DDEFINES=${misra_defines}" -P
        ${CMAKE_SOURCE_DIR}/cmake/gates/GateMisra.cmake)
    set_tests_properties(gate.misra PROPERTIES TIMEOUT 900)
  endif()
endfunction()
