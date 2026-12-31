# Everything that has to be true before a commit.
#
#   cmake -P scripts/verify.cmake                     every preset
#   cmake -DMODE=quick -P scripts/verify.cmake        the default preset only
#   cmake -DSOURCE=index -P scripts/verify.cmake      what is staged, alone
#   cmake -DEXTRA="kqueue;tidy;clang" -P ...          and the extra builds
#   cmake -DJOBS=2 -P scripts/verify.cmake            at most two jobs at once
#   cmake -DSOURCE=index -DWORK=$HOME/cfv -P ...      the staged copy elsewhere
#
# Written in CMake rather than in a shell, because a shell script covers
# half the platforms this library claims and the other half would need a
# batch file kept in step with it - which is the duplication the
# hand-written Makefile was deleted to avoid (D-31). CMake is already
# required to build, so this driver adds nothing at all.
#
# It exists because chaining the steps by hand got a failing tree
# committed once: `ctest | grep passed` matched the word inside "98%
# tests passed". A checkpoint of a broken tree is worse than none, so
# this stops at the first failure and prints that step's output.
#
# SOURCE=index verifies the staged tree in a copy of its own, under
# build-verify/, which is what a commit will contain - not the working
# tree, which may hold the next change half written. The copy and its
# build directories are kept from run to run: only files whose bytes
# changed are written into it, so a build recompiles what the change
# touched and a configure finds its cache. FRESH=ON starts from nothing,
# as every TIER=2 run (a release) does. Tests run JOBS at a time.
#
# TIER=1 or TIER=2 picks the tiers' steps (below, and D-50).
#
# EXTRA steps, each skipped with a note where its tool is missing:
#   kqueue   the macOS and BSD wait handle on Linux, through libkqueue
#   tidy     clang-tidy over the library and Doctor (CF_CLANG_TIDY=ON)
#   clang    the whole suite built with clang
#   valgrind every unit test under memcheck, on an uninstrumented build
#   proofs   the bounded proofs of tests/proofs under CBMC
#   eva      Frama-C's EVA over port, numeric and base (tests/eva,
#            .eva-accepted.txt): no alarm unaccounted for
#   mutation Mull's mutants of lib/*/src against the unit tests, each component
#            held above its floor in .mutation-floors.txt
#            (scripts/check/mutation.py); hours, not minutes
#   wasm     the unit tests built for wasm32-wasi, run under Node's WASI
#   abi      the shared library against the last release's (abidiff);
#            ABI_BASE=<tag> to compare with another
#   shared   the whole suite against a shared library (BUILD_SHARED_LIBS),
#            CI's shared job; the Python binding's tests run only here,
#            since ctypes loads a shared library
#   components every component of lib/ built alone, `cmake -S lib/<c>`, with
#            what it depends on, and its own tests run (D-100): the proof
#            that each one can be taken out
#   tsan     the whole suite under the thread sanitiser (the tsan preset)
#   msan     the whole suite under MemorySanitizer, with no optional library
#            (the msan preset), clang only
#   ubsan-strict the sanitize build with clang's integer, implicit-conversion,
#            nullability and local-bounds groups (the ubsan-strict preset)
#   afl      AFL++ on the libFuzzer harnesses for FUZZ_SECONDS each (default
#            10), through afl-clang-fast (the afl preset)
#   infer    Infer's Pulse, buffer-overrun and liveness checkers over the
#            libraries' sources, a finding not in .infer-ignore.txt failing
#            (scripts/check/infer.py); needs infer and clang
#   yaml     the whole suite with CF_WITH_YAML, where libyaml is installed
#   sizes    compare library sizes with the recorded binutils measurement
#   profiles the five additional build profiles, with full and server
#            requiring zlib and zstd, and full also requiring sqlite3
#   compilers the whole suite against musl (musl-gcc) and with the Tiny C
#            Compiler and the Portable C Compiler, each where installed:
#            the claim that the library needs a C89 compiler and a C
#            library, and nothing about which
#   fuzz     libFuzzer on every reader for FUZZ_SECONDS each (default 10),
#            clang only
#   coverage line coverage of lib/ by the suite, failing below COVERAGE_MIN
#            percent of lines (default 89) or COVERAGE_BRANCH_MIN of
#            branches (default 80): ratchets, raised as tests are added
#   mcdc     MC/DC of lib/ as GCC 14's condition coverage measures it
#            (scripts/check/mcdc.py), failing below MCDC_MIN percent
#            (default 81) of condition outcomes: a ratchet too; the
#            per-file report is build-mcdc/mcdc.txt (D-233)
#   conformance each reader against its standard's own suite, fetched at a
#            pinned commit into SUITES (default WORK/suites, else
#            build-suites/), failing below tests/conformance/floor.txt
#            (docs/Conformance.md)
#
# WORK puts the staged copy somewhere other than build-verify/. Under
# WSL, verifying a checkout on /mnt/c needs it: that filesystem has no
# inotify and no Unix permissions, so the watcher test and Doctor's
# file-permission rule fail there for reasons that are not the code's.
#
# TEST_TIMEOUT is the seconds a test may run that sets no timeout of its
# own (default 900).
#
# JOBS bounds the parallelism of every build, by default to the processors
# there are. A full run builds five
# presets, and unbounded parallel builds have filled a workstation's
# memory doing it.

cmake_minimum_required(VERSION 3.10)

get_filename_component(REPO "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)

if(NOT DEFINED MODE)
  set(MODE "full")
endif()
if(NOT DEFINED SOURCE)
  set(SOURCE "tree")
endif()
if(NOT DEFINED EXTRA)
  set(EXTRA "")
endif()
if(NOT DEFINED FRESH)
  set(FRESH OFF)
endif()

# Tiers (D-50): what a unit needs, and what a release needs. Tier 1 is
# the compilers most users build with - GCC, Clang and MSVC - and every
# commit passes it: the five presets and the clang build here, the quick
# run on Windows. Tier 2 is everything else, run before a release and
# whenever a unit touches what it covers.
# On Windows the quick run is tier 1, and the one place MSVC's analyzer
# runs: the analyze preset, /analyze on the library and Doctor.
# -DMSVC_ANALYZE_QUICK=OFF for the default preset alone.
if(WIN32 AND NOT DEFINED MSVC_ANALYZE_QUICK)
  set(MSVC_ANALYZE_QUICK ON)
endif()

if(DEFINED TIER)
  set(MODE "full")
  if(TIER STREQUAL "1")
    list(APPEND EXTRA clang)
  elseif(TIER STREQUAL "2")
    # A release is verified from nothing: no build directory kept from
    # before can stand in for a clean one.
    set(FRESH ON)
    list(
      APPEND
      EXTRA
      clang
      shared
      components
      valgrind
      proofs
      eva
      wasm
      abi
      tsan
      msan
      ubsan-strict
      afl
      infer
      yaml
      profiles
      sizes
      compilers
      kqueue
      tidy
      fuzz
      coverage
      conformance)
  else()
    message(FATAL_ERROR "TIER is 1 or 2, not \"${TIER}\"")
  endif()
  list(REMOVE_DUPLICATES EXTRA)
endif()

# Faster where the tools are: Ninja over Make, and ccache, so a preset
# rebuilt for the next unit compiles only what changed (the staged copy
# is always at the same path, so the cache hits). Not on Windows, whose
# Visual Studio generator neither needs nor takes them. A generator or
# launcher the caller set wins.
# cmake-lint: disable=W0106
# (ENV{NAME} is the syntax for an environment variable, not a ${NAME}
# missing its dollar.)
if(NOT WIN32)
  find_program(NINJA_EXE ninja)
  if(NINJA_EXE AND NOT DEFINED ENV{CMAKE_GENERATOR})
    set(ENV{CMAKE_GENERATOR} Ninja)
  endif()
  find_program(CCACHE_EXE ccache)
  if(CCACHE_EXE AND NOT DEFINED ENV{CMAKE_C_COMPILER_LAUNCHER})
    set(ENV{CMAKE_C_COMPILER_LAUNCHER} "${CCACHE_EXE}")
    set(ENV{CMAKE_CXX_COMPILER_LAUNCHER} "${CCACHE_EXE}")
  endif()
endif()

if(MODE STREQUAL "quick" AND MSVC_ANALYZE_QUICK)
  set(PRESETS default analyze)
elseif(MODE STREQUAL "quick")
  set(PRESETS default)
else()
  set(PRESETS
      default
      sanitize
      portable
      minimal
      analyze)
endif()

if(DEFINED JOBS)
  set(parallel --parallel ${JOBS})
else()
  # Never without a number: Make then starts all there is at once, and macOS
  # refuses the processes past its limit.
  cmake_host_system_information(RESULT cores QUERY NUMBER_OF_LOGICAL_CORES)
  set(parallel --parallel ${cores})
endif()

# Run one step. Anything other than a zero exit stops the whole run and
# shows the output, because a verification that continues past a failure
# is a verification that reports the last thing instead of the first
# broken thing.
function(step label)
  # Padded so the column of results lines up: the output is what a
  # person scans to find the first failure.
  set(padded "${label}")
  string(LENGTH "${padded}" len)
  while(len LESS 22)
    string(APPEND padded " ")
    math(EXPR len "${len} + 1")
  endwhile()

  execute_process(
    COMMAND ${ARGN}
    WORKING_DIRECTORY "${ROOT}"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE out)
  if(rc EQUAL 0)
    message("${padded}ok")
  elseif(STEP_INFORMATIONAL)
    # A compiler no user is expected to build with (tcc, pcc): its result
    # is shown, and a failure does not stop the verification (2026-11-20).
    message("${padded}FAILED (informational, not counted)")
    string(LENGTH "${out}" outlen)
    if(outlen GREATER 2000)
      math(EXPR from "${outlen} - 2000")
      string(SUBSTRING "${out}" ${from} 2000 out)
    endif()
    message("${out}")
    set(INFORMATIONAL_FAILED
        TRUE
        PARENT_SCOPE)
  else()
    message("${padded}FAILED")
    message("${out}")
    if(WIN32 AND "$ENV{GITHUB_ACTIONS}" STREQUAL "true")
      # The summary remains readable when the job's downloadable log is
      # unavailable. Annotate only the first compiler or CTest diagnostics.
      set(diagnostic "verification stopped at: ${label}")
      # The C++ examples emit C4996 even when they build successfully.
      string(REGEX REPLACE "[^\r\n]*warning C4996:[^\r\n]*" "" relevant "${out}")
      string(REGEX MATCHALL
             "[^\r\n]*(warning C[0-9]+|error [A-Z]+[0-9]+|error:|CMake Error|\\*\\*\\*Failed|\\*\\*\\*Timeout)[^\r\n]*"
             failures "${relevant}")
      set(failure_count 0)
      foreach(failure IN LISTS failures)
        string(APPEND diagnostic "\n${failure}")
        math(EXPR failure_count "${failure_count} + 1")
        if(failure_count EQUAL 8)
          break()
        endif()
      endforeach()
      string(SUBSTRING "${diagnostic}" 0 2500 diagnostic)
      string(REPLACE "%" "%25" diagnostic "${diagnostic}")
      string(REPLACE "\r" "%0D" diagnostic "${diagnostic}")
      string(REPLACE "\n" "%0A" diagnostic "${diagnostic}")
      execute_process(COMMAND "${CMAKE_COMMAND}" -E echo "::error::${diagnostic}")
    endif()
    if(SOURCE STREQUAL "index")
      message("the staged copy is kept at ${ROOT}")
    endif()
    message(FATAL_ERROR "verification stopped at: ${label}")
  endif()
endfunction()

# A build with YAML read through libfyaml (D-62), where the build accepts
# the one installed: the system's, or the one under FYAML_PREFIX. The
# least version is the build's to enforce (lib/serialize/backends.cmake),
# so it is tried rather than looked for, and a libfyaml the build refuses
# skips the step with the build's own reason. Sets fyaml_ok.
function(fyaml_configure dir label)
  set(args "")
  if(DEFINED FYAML_PREFIX)
    set(args -DCMAKE_PREFIX_PATH=${FYAML_PREFIX})
  endif()
  execute_process(
    COMMAND ${CMAKE_COMMAND} -S . -B ${dir} -DCF_WITH_YAML=ON
            -DCF_YAML_BACKEND=libfyaml ${args}
    WORKING_DIRECTORY "${ROOT}"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE out)
  set(padded "${label} config")
  string(LENGTH "${padded}" len)
  while(len LESS 22)
    string(APPEND padded " ")
    math(EXPR len "${len} + 1")
  endwhile()
  if(rc EQUAL 0)
    message("${padded}ok")
    set(fyaml_ok
        TRUE
        PARENT_SCOPE)
  else()
    # CMake wraps a FATAL_ERROR's text over indented lines: joined.
    string(REGEX MATCH "needs libfyaml[^\n]*(\n  [^\n]+)*" why "${out}")
    string(REGEX REPLACE "\n  " " " why "${why}")
    message("${padded}skipped: ${why}")
    set(fyaml_ok
        FALSE
        PARENT_SCOPE)
  endif()
endfunction()

# Where the verification runs: the working tree, or a fresh copy of the
# staged tree. git archive of `git write-tree` is exactly what a commit
# would record, untracked and unstaged files excluded.
if(SOURCE STREQUAL "index")
  find_program(GIT_EXE git)
  if(NOT GIT_EXE)
    message(FATAL_ERROR "SOURCE=index needs git")
  endif()
  if(DEFINED WORK)
    get_filename_component(ROOT "${WORK}/staged" ABSOLUTE)
  else()
    set(ROOT "${REPO}/build-verify/staged")
  endif()
  # The staged tree is extracted beside the last one and only what changed
  # is copied over it, so the build directories inside it are kept and a
  # build compiles what the change touched - not every preset from nothing.
  # FRESH=ON, and every TIER=2 run (a release), start from nothing.
  # Beside ROOT, named from its parent: "${ROOT}/.." does not resolve
  # while ROOT does not exist yet, as on a machine's first run.
  get_filename_component(work_dir "${ROOT}" DIRECTORY)
  set(incoming "${work_dir}/staged.new")
  file(REMOVE_RECURSE "${incoming}")
  file(MAKE_DIRECTORY "${incoming}")
  # From a private copy of the index, so `git write-tree` takes no lock
  # on the real one: a Linux and a Windows run of this script can start
  # together, where the second used to fail on index.lock.
  execute_process(
    COMMAND "${GIT_EXE}" rev-parse --git-path index
    WORKING_DIRECTORY "${REPO}"
    OUTPUT_VARIABLE index
    OUTPUT_STRIP_TRAILING_WHITESPACE)
  if(NOT IS_ABSOLUTE "${index}")
    set(index "${REPO}/${index}")
  endif()
  configure_file("${index}" "${work_dir}/index" COPYONLY)
  set(ENV{GIT_INDEX_FILE} "${work_dir}/index")
  execute_process(
    COMMAND "${GIT_EXE}" write-tree
    WORKING_DIRECTORY "${REPO}"
    OUTPUT_VARIABLE tree
    OUTPUT_STRIP_TRAILING_WHITESPACE
    RESULT_VARIABLE rc)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "git write-tree failed: is this a repository?")
  endif()
  execute_process(
    COMMAND "${GIT_EXE}" archive --format=tar -o "${work_dir}/staged.tar"
            ${tree}
    WORKING_DIRECTORY "${REPO}"
    RESULT_VARIABLE rc)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "git archive failed")
  endif()
  execute_process(COMMAND ${CMAKE_COMMAND} -E tar xf "${work_dir}/staged.tar"
                  WORKING_DIRECTORY "${incoming}")
  file(REMOVE "${work_dir}/staged.tar" "${work_dir}/index")
  unset(ENV{GIT_INDEX_FILE})
  # The archive is not a Git worktree. Keep the exact staged path list for
  # the fetches gate; querying Git from inside it finds the enclosing checkout.
  set(fetch_index "${work_dir}/staged-fetch-index")
  execute_process(
    COMMAND "${GIT_EXE}" ls-tree -r --name-only -z "${tree}"
    WORKING_DIRECTORY "${REPO}"
    OUTPUT_FILE "${fetch_index}"
    RESULT_VARIABLE rc)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "git ls-tree failed for the staged fetches gate")
  endif()
  set(ENV{CF_VERIFY_FETCH_INDEX} "${fetch_index}")
  # A tree archive has no commit to substitute into build-id.txt. Stamp
  # the commit the staged work stands on; its own commit does not exist yet.
  execute_process(
    COMMAND "${GIT_EXE}" -C "${REPO}" rev-parse --short=7 HEAD
    OUTPUT_VARIABLE staged_base
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET
    RESULT_VARIABLE rc)
  if(rc EQUAL 0 AND staged_base MATCHES "^[0-9a-f]+$")
    file(WRITE "${incoming}/cmake/build-id.txt" "${staged_base}\n")
  endif()
  set(ENV{CF_REQUIRE_BUILD_ID} 1)
  # A kept build directory keeps its cache, and a cache keeps an option's
  # old value when its default changes: YAML went on by default and the
  # kept builds went on without it. A change to the options or the presets
  # starts from nothing.
  if(NOT FRESH AND EXISTS "${ROOT}")
    file(
      GLOB old_profiles
      RELATIVE "${ROOT}"
      "${ROOT}/cmake/profiles/*.cmake")
    file(
      GLOB new_profiles
      RELATIVE "${incoming}"
      "${incoming}/cmake/profiles/*.cmake")
    set(profiles ${old_profiles} ${new_profiles})
    list(REMOVE_DUPLICATES profiles)
    foreach(
      f
      cmake/ConfigForgeOptions.cmake
      cmake/ConfigForgeProfile.cmake
      cmake/ConfigForgeCVersion.cmake
      CMakePresets.json
      lib/port/include/configforge/cf_build_options.h
      ${profiles})
      unset(was)
      unset(now)
      if(EXISTS "${ROOT}/${f}")
        file(SHA256 "${ROOT}/${f}" was)
      endif()
      if(EXISTS "${incoming}/${f}")
        file(SHA256 "${incoming}/${f}" now)
      endif()
      if(NOT "${was}" STREQUAL "${now}")
        message("${f} changed: verifying from nothing")
        set(FRESH ON)
        break()
      endif()
    endforeach()
  endif()
  if(FRESH OR NOT EXISTS "${ROOT}")
    file(REMOVE_RECURSE "${ROOT}")
    file(RENAME "${incoming}" "${ROOT}")
    message("verifying the staged tree ${tree}, from nothing")
  else()
    # configure_file(COPYONLY) writes a file only when its bytes differ,
    # so an unchanged source keeps its time and is not rebuilt.
    file(
      GLOB_RECURSE files
      RELATIVE "${incoming}"
      "${incoming}/*")
    set(changed 0)
    foreach(f ${files})
      if(NOT EXISTS "${ROOT}/${f}")
        math(EXPR changed "${changed} + 1")
      else()
        file(SHA256 "${incoming}/${f}" a)
        file(SHA256 "${ROOT}/${f}" b)
        if(NOT a STREQUAL b)
          math(EXPR changed "${changed} + 1")
        endif()
      endif()
      configure_file("${incoming}/${f}" "${ROOT}/${f}" COPYONLY)
    endforeach()
    # And what the index no longer has goes, but for the build directories.
    file(
      GLOB tops
      RELATIVE "${ROOT}"
      "${ROOT}/*")
    foreach(t ${tops})
      if(t MATCHES "^build(-|$)")
        continue()
      endif()
      if(IS_DIRECTORY "${ROOT}/${t}")
        file(
          GLOB_RECURSE have
          RELATIVE "${ROOT}"
          "${ROOT}/${t}/*")
      else()
        set(have "${t}")
      endif()
      foreach(h ${have})
        # Python's bytecode cache, which the binding's test writes beside
        # the sources: it checks itself against them.
        if(h MATCHES "/__pycache__/")
          continue()
        endif()
        if(NOT EXISTS "${incoming}/${h}")
          file(REMOVE "${ROOT}/${h}")
          math(EXPR changed "${changed} + 1")
        endif()
      endforeach()
    endforeach()
    file(REMOVE_RECURSE "${incoming}")
    message("verifying the staged tree ${tree}, ${changed} files changed")
  endif()
else()
  set(ROOT "${REPO}")
endif()

# Every test run under a timeout for the tests that set none of their
# own: a test that hangs fails this step in minutes, rather than holding
# the run for hours (cf_live's thread test under tcc once spun for two).
if(NOT DEFINED TEST_TIMEOUT)
  set(TEST_TIMEOUT 900)
endif()
set(ctest ${CMAKE_CTEST_COMMAND} --timeout ${TEST_TIMEOUT} --output-on-failure)
# Tests run JOBS at a time, as the builds do: they were run one by one,
# and a preset's 150 took longer than building it. Tests that share
# something hold a RESOURCE_LOCK, which ctest honours.
if(DEFINED JOBS)
  list(APPEND ctest --parallel ${JOBS})
endif()

foreach(p ${PRESETS})
  step("${p} configure" ${CMAKE_COMMAND} --preset ${p})
  step(
    "${p} build"
    ${CMAKE_COMMAND}
    --build
    --preset
    ${p}
    ${parallel})
  step("${p} test" ${ctest} --preset ${p})
endforeach()

# Build and test commands for the extra steps. Debug is named because a
# multi-config generator, Visual Studio among them, builds nothing and
# tests nothing without it.
set(build ${CMAKE_COMMAND} --build)
set(test ${ctest} -C Debug --test-dir)
set(debug --config Debug ${parallel})

foreach(x ${EXTRA})
  if(x STREQUAL "sizes")
    find_program(SIZE_EXE size)
    if(SIZE_EXE)
      step(
        "sizes"
        ${CMAKE_COMMAND}
        -DCHECK=ON
        "-DTREE=${tree}"
        -P
        "${ROOT}/scripts/check/sizes.cmake")
    else()
      message("sizes skipped: size is missing")
    endif()
  elseif(x STREQUAL "profiles")
    # Script mode has no platform search path (see the yaml step).
    set(profile_include_paths /usr/include /usr/local/include
                              /opt/homebrew/include /opt/local/include)
    find_path(CF_PROFILE_SQLITE_INCLUDE_DIR sqlite3.h
              PATHS ${profile_include_paths})
    find_path(CF_PROFILE_ZLIB_INCLUDE_DIR zlib.h PATHS ${profile_include_paths})
    find_path(CF_PROFILE_ZSTD_INCLUDE_DIR zstd.h PATHS ${profile_include_paths})
    find_path(CF_PROFILE_LZMA_INCLUDE_DIR lzma.h PATHS ${profile_include_paths})
    find_path(CF_PROFILE_LZ4_INCLUDE_DIR lz4frame.h
              PATHS ${profile_include_paths})
    foreach(
      p
      full
      server
      misra
      embedded-json
      embedded-cbor)
      if((p STREQUAL "full" OR p STREQUAL "server")
         AND (NOT CF_PROFILE_ZLIB_INCLUDE_DIR OR NOT CF_PROFILE_ZSTD_INCLUDE_DIR))
        message("${p} skipped: zlib.h and zstd.h are required")
        continue()
      endif()
      if(p STREQUAL "full"
         AND (NOT CF_PROFILE_SQLITE_INCLUDE_DIR
              OR NOT CF_PROFILE_LZMA_INCLUDE_DIR
              OR NOT CF_PROFILE_LZ4_INCLUDE_DIR))
        message("${p} skipped: sqlite3.h, lzma.h and lz4frame.h are required")
        continue()
      endif()
      step("${p} configure" ${CMAKE_COMMAND} --preset ${p})
      step(
        "${p} build"
        ${build}
        --preset
        ${p}
        ${parallel})
      step("${p} test" ${ctest} --preset ${p})
    endforeach()
  elseif(x STREQUAL "kqueue")
    find_program(PKG_CONFIG_EXE pkg-config)
    set(have 0)
    if(PKG_CONFIG_EXE)
      execute_process(COMMAND "${PKG_CONFIG_EXE}" --exists libkqueue
                      RESULT_VARIABLE have_rc)
      if(have_rc EQUAL 0)
        set(have 1)
      endif()
    endif()
    if(NOT have)
      message("kqueue                skipped: no libkqueue")
      continue()
    endif()
    step(
      "kqueue configure"
      ${CMAKE_COMMAND}
      -S
      .
      -B
      build-kqueue
      -DCF_WAKE_KQUEUE=ON)
    step("kqueue build" ${build} build-kqueue ${debug})
    step(
      "kqueue test"
      ${test}
      build-kqueue
      -R
      "^unit\\.")
  elseif(x STREQUAL "tidy")
    find_program(CLANG_TIDY_EXE clang-tidy)
    if(NOT CLANG_TIDY_EXE)
      message("tidy                  skipped: no clang-tidy")
      continue()
    endif()
    step(
      "tidy configure"
      ${CMAKE_COMMAND}
      -S
      .
      -B
      build-tidy
      -DCF_CLANG_TIDY=ON)
    step("tidy build" ${build} build-tidy ${debug})
  elseif(x STREQUAL "clang")
    find_program(CLANG_EXE clang)
    find_program(CLANGXX_EXE clang++)
    if(NOT CLANG_EXE OR NOT CLANGXX_EXE)
      message("clang                 skipped: no clang")
      continue()
    endif()
    step(
      "clang configure"
      ${CMAKE_COMMAND}
      -S
      .
      -B
      build-clang
      -DCMAKE_C_COMPILER=${CLANG_EXE}
      -DCMAKE_CXX_COMPILER=${CLANGXX_EXE})
    step("clang build" ${build} build-clang ${debug})
    step("clang test" ${test} build-clang)
  elseif(x STREQUAL "abi")
    # The shared library against the last release's, by abidiff (D-56):
    # within one major version from 1.0 on, an incompatible change fails;
    # across a major one it is reported. ABI_BASE names the release to
    # compare with, by default the newest tag that is not this version:
    # a release commit is tagged before it is verified, and the tag on
    # it would compare the release with itself (1.1.0 did, once).
    find_program(ABIDIFF_EXE abidiff)
    find_program(GIT_EXE git)
    if(NOT ABIDIFF_EXE OR NOT GIT_EXE)
      message("abi                   skipped: needs abidiff and git")
      continue()
    endif()
    if(NOT DEFINED ABI_BASE)
      include("${ROOT}/cmake/ConfigForgeVersion.cmake")
      configforge_read_version(this_version)
      execute_process(
        COMMAND ${GIT_EXE} describe --tags --abbrev=0 --match "v*" --exclude
                "v${this_version}" --exclude "v*-rc.*"
        WORKING_DIRECTORY "${REPO}"
        OUTPUT_VARIABLE ABI_BASE
        OUTPUT_STRIP_TRAILING_WHITESPACE)
    endif()
    set(base "${ROOT}/../abi-base")
    file(REMOVE_RECURSE "${base}")
    file(MAKE_DIRECTORY "${base}")
    execute_process(
      COMMAND ${GIT_EXE} archive --format=tar -o "${base}.tar" "${ABI_BASE}"
      WORKING_DIRECTORY "${REPO}"
      RESULT_VARIABLE rc)
    if(NOT rc EQUAL 0)
      message(FATAL_ERROR "abi: no release '${ABI_BASE}' to compare with")
    endif()
    execute_process(COMMAND ${CMAKE_COMMAND} -E tar xf "${base}.tar"
                    WORKING_DIRECTORY "${base}")
    set(abi_opts
        -DBUILD_SHARED_LIBS=ON
        -DCMAKE_BUILD_TYPE=Debug
        -DCF_BUILD_TESTING=OFF
        -DCF_BUILD_TOOLS=OFF
        -DCF_BUILD_EXAMPLES=OFF)
    step(
      "abi base configure"
      ${CMAKE_COMMAND}
      -S
      "${base}"
      -B
      "${base}/build"
      ${abi_opts})
    step(
      "abi base build"
      ${build}
      "${base}/build"
      --target
      configforge
      ${parallel})
    step(
      "abi configure"
      ${CMAKE_COMMAND}
      -S
      .
      -B
      build-abi
      ${abi_opts})
    step(
      "abi build"
      ${build}
      build-abi
      --target
      configforge
      ${parallel})
    file(GLOB old_lib "${base}/build/libconfigforge.so*")
    file(GLOB new_lib "${ROOT}/build-abi/libconfigforge.so*")
    if(NOT old_lib OR NOT new_lib)
      message(FATAL_ERROR "abi: no shared library built to compare")
    endif()
    list(SORT old_lib)
    list(SORT new_lib)
    list(GET old_lib 0 old_lib)
    list(GET new_lib 0 new_lib)
    # The base's headers are in one directory while it has the old layout,
    # and in its build's staged directory (cmake/ConfigForgeStaged.cmake)
    # once it has lib/; this build's are always in its own.
    set(base_headers "${base}/include/configforge")
    if(EXISTS "${base}/lib/config/include/configforge")
      set(base_headers "${base}/build/staged/include/configforge")
    endif()
    execute_process(
      COMMAND
        ${ABIDIFF_EXE} --headers-dir1 "${base_headers}" --headers-dir2
        "${ROOT}/build-abi/staged/include/configforge" ${old_lib} ${new_lib}
      RESULT_VARIABLE abi_rc
      OUTPUT_VARIABLE abi_out
      ERROR_VARIABLE abi_out)
    string(REGEX MATCH "^v?([0-9]+)" _ "${ABI_BASE}")
    set(base_major "${CMAKE_MATCH_1}")
    include("${ROOT}/cmake/ConfigForgeVersion.cmake")
    configforge_read_version(now)
    string(REGEX MATCH "^([0-9]+)" _ "${now}")
    set(now_major "${CMAKE_MATCH_1}")
    # abidiff's status: bit 8 an incompatible change, bit 4 a change,
    # bits 1 and 2 that it could not compare at all.
    math(EXPR incompatible "${abi_rc} & 8")
    math(EXPR broken "${abi_rc} & 3")
    if(broken)
      message("${abi_out}")
      message(FATAL_ERROR "abi: abidiff could not compare (status ${abi_rc})")
    elseif(
      incompatible
      AND now_major GREATER_EQUAL 1
      AND now_major EQUAL base_major)
      message("abi                   FAILED")
      message("${abi_out}")
      message(FATAL_ERROR "an incompatible change within ${now_major}.x")
    elseif(abi_rc EQUAL 0)
      message("abi                   ok (same as ${ABI_BASE})")
    else()
      message("abi                   ok (${ABI_BASE} -> ${now}, a major "
              "release may change it):\n${abi_out}")
    endif()
  elseif(x STREQUAL "wasm")
    # WebAssembly, WASI preview 1 (D-55): the unit tests built for wasm32
    # and run under Node's WASI. A 32-bit size_t, no threads, no file
    # notification - the target that found an image header whose count
    # wrapped where size_t is 32 bits.
    find_program(CLANG_EXE clang)
    find_program(WASM_LD_EXE wasm-ld)
    find_program(NODE_EXE node)
    if(NOT CLANG_EXE
       OR NOT WASM_LD_EXE
       OR NOT NODE_EXE)
      message("wasm                  skipped: needs clang, wasm-ld and node")
      continue()
    endif()
    step(
      "wasm configure"
      ${CMAKE_COMMAND}
      -S
      .
      -B
      build-wasm
      --toolchain
      cmake/toolchains/wasm32-wasi.cmake)
    step("wasm build" ${build} build-wasm ${parallel})
    step(
      "wasm test"
      ${test}
      build-wasm
      -R
      "^(unit|playground)\\.")
  elseif(x STREQUAL "proofs")
    # The bounded proofs (docs/Safety.md): no input of up to a bound
    # makes the proved functions read or write out of bounds or overflow.
    find_program(CBMC_EXE cbmc)
    if(NOT CBMC_EXE)
      message("proofs                skipped: no cbmc")
      continue()
    endif()
    step(
      "proofs"
      ${CMAKE_COMMAND}
      -DSRC=${ROOT}
      -DSTAGED=${ROOT}/build/staged/include
      -P
      ${ROOT}/scripts/check/proofs.cmake)
  elseif(x STREQUAL "eva")
    # Frama-C's EVA over the bottom components: every alarm is fixed or
    # listed with its reason in .eva-accepted.txt (docs/Safety.md).
    find_program(FRAMAC_EXE frama-c HINTS /opt/cf-tools/bin)
    if(NOT FRAMAC_EXE)
      message("eva                   skipped: no frama-c")
      continue()
    endif()
    step(
      "eva"
      ${CMAKE_COMMAND}
      -DSRC=${ROOT}
      -DFRAMAC=${FRAMAC_EXE}
      -DSTAGED=${ROOT}/build/staged/include
      -P
      ${ROOT}/scripts/check/eva.cmake)
  elseif(x STREQUAL "mutation")
    # Mull's mutants of lib/*/src against every unit test: the share each
    # component's tests kill, held above .mutation-floors.txt. Hours, so
    # never implied by a release: it is asked for. -DMUTATION_TESTS=<regex>
    # runs only the tests the regex finds, and then no floor applies.
    find_program(MULL_EXE mull-runner-21)
    find_program(CLANG21_EXE clang-21)
    find_program(
      PYTHON3_EXE
      NAMES python3 python
      HINTS /opt/cf-tools/bin)
    if(NOT MULL_EXE
       OR NOT CLANG21_EXE
       OR NOT PYTHON3_EXE
       OR WIN32)
      message("mutation              skipped: no mull-runner-21")
      continue()
    endif()
    # The report directory is emptied first: a report never mixes two runs.
    file(REMOVE_RECURSE "${ROOT}/build-mutation/mutation")
    step("mutation configure" ${CMAKE_COMMAND} --preset mutation)
    step("mutation build" ${build} --preset mutation ${parallel})
    set(mutation_tests "")
    set(mutation_floors --floors .mutation-floors.txt)
    if(DEFINED MUTATION_TESTS)
      set(mutation_tests --tests ${MUTATION_TESTS})
      set(mutation_floors "")
    endif()
    step(
      "mutation run"
      ${PYTHON3_EXE}
      scripts/check/mutation.py
      run
      --build
      build-mutation
      --out
      build-mutation/mutation
      ${mutation_tests})
    step(
      "mutation report"
      ${PYTHON3_EXE}
      scripts/check/mutation.py
      report
      ${mutation_floors}
      build-mutation/mutation)
  elseif(x STREQUAL "valgrind")
    # Every unit test under Valgrind's memcheck: what AddressSanitizer
    # cannot see - a read of memory that was allocated and never
    # written, a leak in a test that ends - on an uninstrumented build,
    # the one that ships. Each test runs through a wrapper, the build's
    # emulator, so the tests' own working directories still apply.
    find_program(VALGRIND_EXE valgrind)
    if(NOT VALGRIND_EXE)
      message("valgrind              skipped: no valgrind")
      continue()
    endif()
    set(wrap "${ROOT}/memcheck.sh")
    file(
      WRITE "${wrap}"
      "#!/bin/sh\nCF_UNDER_VALGRIND=1\nexport CF_UNDER_VALGRIND\n"
      "exec ${VALGRIND_EXE} -q --error-exitcode=99 "
      "--leak-check=full --errors-for-leak-kinds=definite "
      "--track-origins=yes \"$@\"\n")
    execute_process(COMMAND chmod +x "${wrap}")
    step(
      "valgrind configure"
      ${CMAKE_COMMAND}
      -S
      .
      -B
      build-valgrind
      -DCMAKE_BUILD_TYPE=Debug
      -DCF_WITH_CXX=OFF
      -DCMAKE_CROSSCOMPILING_EMULATOR=${wrap})
    step("valgrind build" ${build} build-valgrind ${debug})
    step(
      "valgrind test"
      ${test}
      build-valgrind
      -R
      "^unit\\.")
  elseif(x STREQUAL "shared")
    step(
      "shared configure"
      ${CMAKE_COMMAND}
      -S
      .
      -B
      build-shared
      -DBUILD_SHARED_LIBS=ON)
    step("shared build" ${build} build-shared ${debug})
    step("shared test" ${test} build-shared)
  elseif(x STREQUAL "components")
    # gate.components (D-100): each component is a project of its own, and
    # builds with only what its declaration names. Not a ctest gate: a
    # configure for each is too slow for every build.
    file(
      GLOB components
      LIST_DIRECTORIES true
      RELATIVE "${ROOT}/lib"
      "${ROOT}/lib/*")
    foreach(c ${components})
      if(NOT EXISTS "${ROOT}/lib/${c}/CMakeLists.txt")
        continue()
      endif()
      step(
        "${c} alone configure"
        ${CMAKE_COMMAND}
        -S
        lib/${c}
        -B
        build-components/${c}
        -DBUILD_TESTING=ON)
      step("${c} alone build" ${build} build-components/${c} ${debug})
      step("${c} alone test" ${test} build-components/${c})
    endforeach()
  elseif(x STREQUAL "compilers")
    # name:compiler:extra option. pcc and tcc have no atomics, so their
    # builds are the single-threaded one the support matrix promises for
    # such a toolchain. C++ is off in all three: the wrapper's tests would link
    # a C++ runtime built for another C library.
    # pcc also warns at glibc's own headers (__cold__ in stdio.h), which
    # nothing can mark as system headers there, so its warnings are shown
    # and not fatal.
    # tcc has no atomics either, and defines no __GNUC__ to pretend
    # otherwise: cf_port.h refuses a threaded build of it.
    foreach(entry musl:musl-gcc: tcc:tcc:-DCF_SINGLE_THREADED=ON
                  pcc:pcc:-DCF_SINGLE_THREADED=ON|-DCF_WERROR=OFF)
      string(REPLACE ":" ";" parts "${entry}")
      list(GET parts 0 name)
      list(GET parts 1 cc)
      list(LENGTH parts n)
      set(extra "")
      if(n GREATER 2)
        list(GET parts 2 extra)
        string(REPLACE "|" ";" extra "${extra}")
      endif()
      find_program(CC_${name} ${cc})
      if(NOT CC_${name})
        message("${name}                  skipped: no ${cc}")
        continue()
      endif()
      # tcc and pcc prove the C89 floor on other front ends, but no user
      # is expected to build with them: their failures are reported, not
      # counted. musl is a C library real systems use, and counts.
      set(STEP_INFORMATIONAL FALSE)
      if(name STREQUAL "tcc" OR name STREQUAL "pcc")
        set(STEP_INFORMATIONAL TRUE)
      endif()
      set(INFORMATIONAL_FAILED FALSE)
      step(
        "${name} configure"
        ${CMAKE_COMMAND}
        -S
        .
        -B
        build-${name}
        -DCMAKE_C_COMPILER=${CC_${name}}
        -DCF_WITH_CXX=OFF
        ${extra})
      if(NOT INFORMATIONAL_FAILED)
        step("${name} build" ${build} build-${name} ${debug})
      endif()
      if(NOT INFORMATIONAL_FAILED)
        step("${name} test" ${test} build-${name})
      endif()
    endforeach()
    set(STEP_INFORMATIONAL FALSE)
  elseif(x STREQUAL "yaml")
    # Named, because a -P script has no platform search path: the
    # configure step below finds it properly; this only decides whether
    # to try.
    find_path(YAML_H yaml.h PATHS /usr/include /usr/local/include
                                  /opt/homebrew/include /opt/local/include)
    if(NOT YAML_H)
      message("yaml                  skipped: no libyaml")
      continue()
    endif()
    step(
      "yaml configure"
      ${CMAKE_COMMAND}
      -S
      .
      -B
      build-yaml
      -DCF_WITH_YAML=ON
      -DCF_YAML_BACKEND=libyaml)
    step("yaml build" ${build} build-yaml ${debug})
    step("yaml test" ${test} build-yaml)
    # And through libfyaml, where one the build accepts is installed.
    fyaml_configure(build-yaml-fy "yaml libfyaml")
    if(NOT fyaml_ok)
      continue()
    endif()
    step("yaml libfyaml build" ${build} build-yaml-fy ${debug})
    step("yaml libfyaml test" ${test} build-yaml-fy)
  elseif(x STREQUAL "fuzz")
    find_program(CLANG_EXE clang)
    if(NOT CLANG_EXE OR WIN32)
      message("fuzz                  skipped: no clang with libFuzzer")
      continue()
    endif()
    if(NOT DEFINED FUZZ_SECONDS)
      set(FUZZ_SECONDS 10)
    endif()
    # The targets of the unpacking methods, where their libraries are. Script mode
    # has no platform search path (see the yaml step).
    set(fuzz_methods "")
    foreach(method ZLIB ZSTD LZMA LZ4)
      string(TOLOWER ${method} header)
      find_path(CF_FUZZ_${method}_INCLUDE_DIR ${header}.h
                PATHS /usr/include /usr/local/include /opt/homebrew/include
                      /opt/local/include)
      if(CF_FUZZ_${method}_INCLUDE_DIR)
        list(APPEND fuzz_methods -DCF_WITH_${method}=ON)
      endif()
    endforeach()
    if(fuzz_methods)
      list(APPEND fuzz_methods -DCF_WITH_COMPRESS=ON)
    endif()
    # The scripts of SQL are run where SQLite is (Q-2).
    find_path(CF_FUZZ_SQLITE_INCLUDE_DIR sqlite3.h
              PATHS /usr/include /usr/local/include /opt/homebrew/include
                    /opt/local/include)
    if(CF_FUZZ_SQLITE_INCLUDE_DIR)
      list(APPEND fuzz_methods -DCF_WITH_SQLITE=ON)
    endif()
    step(
      "fuzz configure"
      ${CMAKE_COMMAND}
      --preset
      fuzz
      -DCF_FUZZ_SECONDS=${FUZZ_SECONDS}
      ${fuzz_methods})
    step(
      "fuzz build"
      ${CMAKE_COMMAND}
      --build
      --preset
      fuzz
      ${parallel})
    step("fuzz run" ${ctest} --preset fuzz)
  elseif(x STREQUAL "coverage")
    find_program(GCOVR_EXE gcovr)
    if(NOT GCOVR_EXE OR MSVC)
      message("coverage              skipped: no gcovr")
      continue()
    endif()
    if(NOT DEFINED COVERAGE_MIN)
      set(COVERAGE_MIN 89)
    endif()
    if(NOT DEFINED COVERAGE_BRANCH_MIN)
      set(COVERAGE_BRANCH_MIN 80)
    endif()
    step("coverage configure" ${CMAKE_COMMAND} --preset coverage)
    step(
      "coverage build"
      ${CMAKE_COMMAND}
      --build
      --preset
      coverage
      ${parallel})
    step("coverage test" ${ctest} --preset coverage)
    # gcov's branch counts can come out negative (GCC bug 68080), which
    # gcovr refuses by default; they are branches, and the gate is on
    # lines.
    step(
      "coverage >= ${COVERAGE_MIN}/${COVERAGE_BRANCH_MIN}%"
      ${GCOVR_EXE}
      -r
      .
      --filter
      lib/[^/]*/src/
      --gcov-ignore-parse-errors=negative_hits.warn_once_per_file
      --fail-under-line
      ${COVERAGE_MIN}
      --fail-under-branch
      ${COVERAGE_BRANCH_MIN}
      --txt-summary
      build-coverage)
  elseif(x STREQUAL "mcdc")
    # MC/DC as GCC 14's condition coverage measures it (D-233): the share of
    # condition outcomes the suite covers, held by a floor that only rises.
    find_program(
      PYTHON3_EXE
      NAMES python3 python
      HINTS /opt/cf-tools/bin)
    find_program(GCC_EXE gcc)
    find_program(GCOV_EXE gcov)
    set(gcc_version 0)
    if(GCC_EXE)
      execute_process(
        COMMAND "${GCC_EXE}" -dumpfullversion -dumpversion
        OUTPUT_VARIABLE gcc_version
        OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    endif()
    if(NOT GCC_EXE
       OR NOT GCOV_EXE
       OR NOT PYTHON3_EXE
       OR MSVC
       OR gcc_version VERSION_LESS 14)
      message("mcdc                  skipped: no GCC 14")
      continue()
    endif()
    # 81.2% measured by L-25 (9875 of 12160 outcomes), rounded down: a
    # ratchet, raised as tests are added, never lowered (D-233).
    if(NOT DEFINED MCDC_MIN)
      set(MCDC_MIN 81)
    endif()
    step("mcdc configure" ${CMAKE_COMMAND} --preset mcdc)
    step(
      "mcdc build"
      ${CMAKE_COMMAND}
      --build
      --preset
      mcdc
      ${parallel})
    step("mcdc test" ${ctest} --preset mcdc)
    step(
      "mcdc >= ${MCDC_MIN}%"
      "${PYTHON3_EXE}"
      scripts/check/mcdc.py
      build-mcdc
      --root
      .
      --filter
      lib/[^/]*/src/
      --min
      ${MCDC_MIN}
      --report
      build-mcdc/mcdc.txt
      --gcov
      "${GCOV_EXE}")
  elseif(x STREQUAL "tsan")
    if(WIN32)
      message("tsan                  skipped: no thread sanitiser here")
      continue()
    endif()
    step("tsan configure" ${CMAKE_COMMAND} --preset tsan)
    step(
      "tsan build"
      ${CMAKE_COMMAND}
      --build
      --preset
      tsan
      ${parallel})
    # The thread sanitiser maps its shadow memory at fixed addresses, and
    # a kernel that randomises mmap with more bits than the runtime
    # expects (Linux 6.x defaults to 32) puts a library in the way: the
    # tests then die with "unexpected memory mapping" before running a
    # line. With address randomisation off for the run, they do not.
    find_program(SETARCH_EXE setarch)
    if(SETARCH_EXE)
      execute_process(
        COMMAND uname -m
        OUTPUT_VARIABLE arch
        OUTPUT_STRIP_TRAILING_WHITESPACE)
      step(
        "tsan test"
        ${SETARCH_EXE}
        ${arch}
        -R
        ${ctest}
        --preset
        tsan)
    else()
      step("tsan test" ${ctest} --preset tsan)
    endif()
  elseif(x STREQUAL "msan")
    find_program(CLANG_EXE clang)
    if(NOT CLANG_EXE OR WIN32)
      message("msan                  skipped: no clang with MemorySanitizer")
      continue()
    endif()
    step("msan configure" ${CMAKE_COMMAND} --preset msan)
    step(
      "msan build"
      ${CMAKE_COMMAND}
      --build
      --preset
      msan
      ${parallel})
    # MemorySanitizer maps its shadow at fixed addresses, as the thread
    # sanitiser does: see tsan above for why address randomisation goes
    # off for the run.
    find_program(SETARCH_EXE setarch)
    if(SETARCH_EXE)
      execute_process(
        COMMAND uname -m
        OUTPUT_VARIABLE arch
        OUTPUT_STRIP_TRAILING_WHITESPACE)
      step(
        "msan test"
        ${SETARCH_EXE}
        ${arch}
        -R
        ${ctest}
        --preset
        msan)
    else()
      step("msan test" ${ctest} --preset msan)
    endif()
  elseif(x STREQUAL "ubsan-strict")
    find_program(CLANG_EXE clang)
    if(NOT CLANG_EXE OR WIN32)
      message("ubsan-strict          skipped: no clang")
      continue()
    endif()
    step("ubsan-strict configure" ${CMAKE_COMMAND} --preset ubsan-strict)
    step(
      "ubsan-strict build"
      ${CMAKE_COMMAND}
      --build
      --preset
      ubsan-strict
      ${parallel})
    step("ubsan-strict test" ${ctest} --preset ubsan-strict)
  elseif(x STREQUAL "afl")
    find_program(AFL_CC_EXE afl-clang-fast)
    find_program(AFL_FUZZ_EXE afl-fuzz)
    if(NOT AFL_CC_EXE
       OR NOT AFL_FUZZ_EXE
       OR WIN32)
      message(
        "afl                   skipped: no AFL++ (afl-clang-fast, afl-fuzz)")
      continue()
    endif()
    if(NOT DEFINED FUZZ_SECONDS)
      set(FUZZ_SECONDS 10)
    endif()
    step("afl configure" ${CMAKE_COMMAND} --preset afl)
    step(
      "afl build"
      ${CMAKE_COMMAND}
      --build
      --preset
      afl
      ${parallel})
    step(
      "afl run"
      ${CMAKE_COMMAND}
      -DBUILD=build-afl
      -DSECONDS=${FUZZ_SECONDS}
      -P
      ${ROOT}/scripts/check/afl.cmake)
  elseif(x STREQUAL "infer")
    # Infer follows a null, an uninitialised value or a use after free
    # across function calls and an index across calls, which clang-tidy,
    # cppcheck and -fanalyzer do not. Its exit code is not used:
    # scripts/check/infer.py reads the report and the exceptions in
    # .infer-ignore.txt. A build of the libraries alone, with clang (so the
    # recorded flags are ones Infer's front end knows) and no optional
    # library (Infer would see their headers and not their code).
    find_program(INFER_EXE infer HINTS /opt/cf-tools/bin
                                       $ENV{HOME}/cf-tools/infer-1.3.0/bin)
    find_program(CLANG_EXE clang)
    find_program(
      PYTHON3_EXE
      NAMES python3 python
      HINTS /opt/cf-tools/bin)
    if(NOT INFER_EXE
       OR NOT CLANG_EXE
       OR NOT PYTHON3_EXE
       OR WIN32)
      message("infer                 skipped: no infer")
      continue()
    endif()
    step(
      "infer configure"
      ${CMAKE_COMMAND}
      -S
      .
      -B
      build-infer
      -DCMAKE_C_COMPILER=clang
      -DCMAKE_BUILD_TYPE=Debug
      -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
      -DCF_BUILD_TESTING=OFF
      -DCF_BUILD_EXAMPLES=OFF
      -DCF_BUILD_TOOLS=OFF
      -DCF_WITH_CXX=OFF
      -DCF_WITH_SQLITE=OFF)
    step(
      "infer build"
      ${CMAKE_COMMAND}
      --build
      build-infer
      --target
      configforge
      configforge_serialize
      ${parallel})
    # Infer's results directory is rebuilt every run: a stale report must
    # not stand for this run's.
    file(REMOVE_RECURSE "${ROOT}/build-infer/infer-out")
    step(
      "infer run"
      ${INFER_EXE}
      run
      --compilation-database
      build-infer/compile_commands.json
      --project-root
      .
      --results-dir
      build-infer/infer-out
      --no-default-checkers
      --pulse
      --bufferoverrun
      --liveness
      --disable-issue-type
      INTEGER_OVERFLOW_L2
      --disable-issue-type
      BUFFER_OVERRUN_L3
      --disable-issue-type
      BUFFER_OVERRUN_L4
      --disable-issue-type
      BUFFER_OVERRUN_L5
      --report-force-relative-path)
    step(
      "infer report"
      ${PYTHON3_EXE}
      scripts/check/infer.py
      build-infer
      .)
  elseif(x STREQUAL "conformance")
    find_program(GIT_EXE git)
    # setup.sh's environment first: it has json5, the reference reader
    # for JSON5's values, beside the system's packages.
    find_program(
      PYTHON3_EXE
      NAMES python3 python
      HINTS /opt/cf-tools/bin)
    if(NOT GIT_EXE OR NOT PYTHON3_EXE)
      message("conformance           skipped: needs git and Python 3")
      continue()
    endif()
    # The suites, each at the commit docs/Conformance.md records, fetched
    # once and kept outside the staged copy so a later run reuses them.
    # Byte for byte: a checkout that rewrote line endings would change
    # what the documents say.
    if(NOT DEFINED SUITES)
      if(DEFINED WORK)
        set(SUITES "${WORK}/suites")
      else()
        set(SUITES "${REPO}/build-suites")
      endif()
    endif()
    set(url_JSONTestSuite https://github.com/nst/JSONTestSuite)
    set(commit_JSONTestSuite 1ef36fa01286573e846ac449e8683f8833c5b26a)
    set(url_toml-test https://github.com/toml-lang/toml-test)
    set(commit_toml-test 96fd088448ec0f4d9f061c730ed7854399c46faf)
    # The YAML suite's data branch: its cases as files, in.yaml and all.
    set(url_yaml-test-suite-data https://github.com/yaml/yaml-test-suite)
    set(commit_yaml-test-suite-data 6ad3d2c62885d82fc349026c136ef560838fdf3d)
    set(url_json5-tests https://github.com/json5/json5-tests)
    set(commit_json5-tests ceb24d4080137d70833f86c25659c1331b80a387)
    # RFC 8949 Appendix A as data (appendix_a.json); the malformed items of
    # Appendix F.1 are in scripts/check/conformance.py.
    set(url_cbor-test-vectors https://github.com/cbor/test-vectors)
    set(commit_cbor-test-vectors aba89b653e484bc8573c22f3ff35641d79dfd8c1)
    # MessagePack's exams (dist/msgpack-test-suite.json, release 1.0.0); the
    # malformed items are in scripts/check/conformance.py (D-141).
    set(url_msgpack-test-suite https://github.com/kawanet/msgpack-test-suite)
    set(commit_msgpack-test-suite e04f6edeaae589c768d6b70fcce80aa786b7800e)
    # The bson-corpus of the MongoDB specifications (D-142).
    set(url_specifications https://github.com/mongodb/specifications)
    set(commit_specifications 49d9ac24315a5d4b3d0ab367bdc42b4374dd5e6d)
    # Amazon Ion's own tests, of which the binary ones are read (D-142).
    set(url_ion-tests https://github.com/amazon-ion/ion-tests)
    set(commit_ion-tests 2635ef953324c496f300ecc684c3578d3086dd10)
    # HashiCorp's own tests of HCL (D-144).
    set(url_hcl https://github.com/hashicorp/hcl)
    set(commit_hcl 94e232b58b12531a80299e3aa7566f345e17c21b)
    # The JVM's reader of HOCON and its tests (D-145).
    set(url_lightbend_config https://github.com/lightbend/config)
    set(commit_lightbend_config a9e5a9d1c6c9e73a520628a0d30ac92eb41a66d7)
    # KDL's specification and its cases (D-146).
    set(url_kdl-org_kdl https://github.com/kdl-org/kdl)
    set(commit_kdl-org_kdl 89c1087d5e7f530de328f18b6a0fad54ca8ea227)
    foreach(
      sname
      JSONTestSuite
      toml-test
      yaml-test-suite-data
      json5-tests
      cbor-test-vectors
      msgpack-test-suite
      specifications
      ion-tests
      hcl
      lightbend_config
      kdl-org_kdl)
      set(surl "${url_${sname}}")
      set(scommit "${commit_${sname}}")
      set(dir "${SUITES}/${sname}")
      execute_process(
        COMMAND "${GIT_EXE}" -C "${dir}" rev-parse HEAD
        OUTPUT_VARIABLE have
        OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET
        RESULT_VARIABLE rc)
      if(NOT rc EQUAL 0 OR NOT have STREQUAL scommit)
        file(REMOVE_RECURSE "${dir}")
        file(MAKE_DIRECTORY "${dir}")
        step(
          "fetch ${sname}"
          "${GIT_EXE}"
          -C
          "${dir}"
          -c
          init.defaultBranch=main
          init
          -q)
        step(
          "fetch ${sname}"
          "${GIT_EXE}"
          -C
          "${dir}"
          -c
          core.autocrlf=false
          fetch
          -q
          --depth
          1
          "${surl}"
          ${scommit})
        step(
          "fetch ${sname}"
          "${GIT_EXE}"
          -C
          "${dir}"
          -c
          core.autocrlf=false
          checkout
          -q
          FETCH_HEAD)
      endif()
    endforeach()
    # YAML through the built-in parser here (D-69), and through libyaml and
    # libfyaml below, each against floors of its own.
    step(
      "conformance configure"
      ${CMAKE_COMMAND}
      -S
      .
      -B
      build-conformance
      -DCF_WITH_YAML=ON
      -DCF_YAML_BACKEND=builtin)
    step(
      "conformance build"
      ${build}
      build-conformance
      --target
      conform
      ${debug})
    if(EXISTS "${ROOT}/build-conformance/tests/conformance/Debug/conform.exe")
      set(conform
          "${ROOT}/build-conformance/tests/conformance/Debug/conform.exe")
    else()
      set(conform "${ROOT}/build-conformance/tests/conformance/conform")
    endif()
    step(
      "conformance"
      "${PYTHON3_EXE}"
      scripts/check/conformance.py
      "${conform}"
      "${SUITES}"
      --floor
      tests/conformance/floor.txt)
    step(
      "conformance self"
      "${PYTHON3_EXE}"
      scripts/check/conformance.py
      --self
      "${conform}"
      .)
    # D-109: every valid document of the suites through every ordered pair
    # of the six writing formats (the built-in YAML parser's build only).
    step(
      "conformance pairs build"
      ${build}
      build-conformance
      --target
      codec_pairs
      ${debug})
    if(EXISTS "${ROOT}/build-conformance/tests/codec/Debug/codec_pairs.exe")
      set(pairs "${ROOT}/build-conformance/tests/codec/Debug/codec_pairs.exe")
    else()
      set(pairs "${ROOT}/build-conformance/tests/codec/codec_pairs")
    endif()
    step(
      "conformance pairs"
      "${PYTHON3_EXE}"
      scripts/check/pairs.py
      "${pairs}"
      "${SUITES}")
    # libyaml, where it is installed, as the yaml step decides it.
    find_path(CONFORM_YAML_H yaml.h
              PATHS /usr/include /usr/local/include /opt/homebrew/include
                    /opt/local/include)
    if(CONFORM_YAML_H)
      step(
        "conformance ly config"
        ${CMAKE_COMMAND}
        -S
        .
        -B
        build-conformance-ly
        -DCF_WITH_YAML=ON
        -DCF_YAML_BACKEND=libyaml)
      step(
        "conformance ly build"
        ${build}
        build-conformance-ly
        --target
        conform
        ${debug})
      if(EXISTS
         "${ROOT}/build-conformance-ly/tests/conformance/Debug/conform.exe")
        set(conform_ly
            "${ROOT}/build-conformance-ly/tests/conformance/Debug/conform.exe")
      else()
        set(conform_ly "${ROOT}/build-conformance-ly/tests/conformance/conform")
      endif()
      step(
        "conformance libyaml"
        "${PYTHON3_EXE}"
        scripts/check/conformance.py
        "${conform_ly}"
        "${SUITES}"
        --floor
        tests/conformance/floor.txt
        --yaml-name
        yaml-libyaml)
    endif()
    # YAML through libfyaml too, scored against its own floor, where the
    # yaml step would build it.
    fyaml_configure(build-conformance-fy "conformance fy")
    if(fyaml_ok)
      step(
        "conformance fy build"
        ${build}
        build-conformance-fy
        --target
        conform
        ${debug})
      step(
        "conformance libfyaml"
        "${PYTHON3_EXE}"
        scripts/check/conformance.py
        "${ROOT}/build-conformance-fy/tests/conformance/conform"
        "${SUITES}"
        --floor
        tests/conformance/floor.txt
        --yaml-name
        yaml-libfyaml)
    endif()
  else()
    message(
      FATAL_ERROR
        "unknown EXTRA step '${x}': kqueue, tidy, clang, "
        "shared, components, valgrind, proofs, eva, wasm, abi, tsan, msan, "
        "ubsan-strict, afl, infer, yaml, profiles, sizes, compilers, fuzz, "
        "coverage, mcdc, mutation or conformance")
  endif()
endforeach()

# The staged copy and its build directories are kept for the next run,
# which then builds only what changed; FRESH=ON removes them first.
# Only what this script made is ever removed: WORK may hold other things.

# The formatter rewrites and the gate reports, so this only checks:
# `cmake -P scripts/format.cmake` is the fix. A verification that edited
# the tree would hide a disagreement instead of surfacing it.
message("")
message("all green")
