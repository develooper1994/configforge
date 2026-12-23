# Can anyone actually use this?
#
# Everything else here tests the library from inside its own build,
# where every header is on the include path whether or not it is
# installed and every target property is already set. A consumer has
# none of that: it finds a package, links a target, and includes the
# umbrella header. A header left out of the install list breaks there
# and nowhere else.
#
# Installing from the existing build tree rather than making a second
# one, so the whole check costs a copy and one small compile.

# Not under a sanitiser. The installed library is instrumented and the
# consumer is not, so it fails to link - correctly. A sanitised build is
# not a shippable artifact, so "can a consumer use this" is not a
# question that applies there, and a gate that fires on correct code
# teaches people to ignore it.
# Warnings are errors unless the build said otherwise (CF_WERROR): the
# Portable C Compiler warns at the C library's own headers.
set(werror -Werror)
if(DEFINED WERROR AND NOT WERROR)
  set(werror "")
endif()

if(SANITIZE)
  message("install gate: skipped under the sanitiser")
  return()
endif()

set(prefix "${BIN}/install-check")
set(work "${BIN}/consumer-check")
file(REMOVE_RECURSE "${prefix}" "${work}")

set(consumer_args "-DCMAKE_C_COMPILER=${CC}")
set(compile_c "${CC}")
set(link_c "${CC}")
if(CROSS)
  # The installed CMake package is in our staging prefix, outside any root
  # used by the toolchain to look up the target's system packages.
  list(
    APPEND
    consumer_args
    "-DConfigForge_DIR=${prefix}/${INSTALL_LIBDIR}/cmake/ConfigForge"
    "-DCMAKE_C_FLAGS=${C_FLAGS}"
    "-DCMAKE_EXE_LINKER_FLAGS=${LINK_FLAGS}")
  if(TOOLCHAIN)
    list(APPEND consumer_args "-DCMAKE_TOOLCHAIN_FILE=${TOOLCHAIN}")
  endif()
  if(WITH_CXX)
    list(APPEND consumer_args "-DCMAKE_CXX_COMPILER=${CXX}"
         "-DCMAKE_CXX_FLAGS=${CXX_FLAGS}")
  endif()
  if(SYSROOT)
    list(APPEND consumer_args "-DCMAKE_SYSROOT=${SYSROOT}")
  endif()
  if(SYSROOT_COMPILE)
    list(APPEND consumer_args "-DCMAKE_SYSROOT_COMPILE=${SYSROOT_COMPILE}")
  else()
    set(SYSROOT_COMPILE "${SYSROOT}")
  endif()
  if(SYSROOT_LINK)
    list(APPEND consumer_args "-DCMAKE_SYSROOT_LINK=${SYSROOT_LINK}")
  else()
    set(SYSROOT_LINK "${SYSROOT}")
  endif()
  if(SYSROOT_COMPILE)
    list(APPEND compile_c "--sysroot=${SYSROOT_COMPILE}")
  endif()
  if(SYSROOT_LINK)
    list(APPEND link_c "--sysroot=${SYSROOT_LINK}")
  endif()
  separate_arguments(c_flags UNIX_COMMAND "${C_FLAGS}")
  separate_arguments(link_flags UNIX_COMMAND "${LINK_FLAGS}")
  list(APPEND compile_c ${c_flags})
  list(APPEND link_c ${c_flags} ${link_flags})
else()
  set(EMULATOR "")
endif()

execute_process(
  COMMAND ${CMAKE_COMMAND} --install "${BIN}" --prefix "${prefix}"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE out)
if(NOT rc EQUAL 0)
  message("${out}")
  message(FATAL_ERROR "the library does not install")
endif()

execute_process(
  COMMAND
    ${CMAKE_COMMAND} -S "${SRC}/tests/consumer" -B "${work}"
    -DCMAKE_PREFIX_PATH=${prefix} -DCF_CONSUMER_CXX=${WITH_CXX} ${consumer_args}
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE out)
if(NOT rc EQUAL 0)
  message("${out}")
  message(FATAL_ERROR "find_package(ConfigForge) does not work")
endif()

execute_process(
  COMMAND ${CMAKE_COMMAND} --build "${work}"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE out)
if(NOT rc EQUAL 0)
  message("${out}")
  message(FATAL_ERROR "a consumer cannot compile against the installed package")
endif()

execute_process(
  COMMAND ${EMULATOR} "${work}/consumer"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE out)
if(NOT rc EQUAL 0)
  message("${out}")
  message(FATAL_ERROR "the consumer compiles but does not run")
endif()
message("${out}")

# The serialization library alone: linked without libconfigforge.
execute_process(
  COMMAND ${EMULATOR} "${work}/consumer_serialize"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE out)
# Without JSON the program says so, and that is what is expected of it.
if(EXPECT_JSON)
  set(serialize_says "^serialize ok: ")
else()
  set(serialize_says "^serialize: no json in this build")
endif()
if(NOT rc EQUAL 0 OR NOT out MATCHES "${serialize_says}")
  message("${out}")
  message(FATAL_ERROR "a program cannot use the serialization library alone")
endif()
message("${out}")

if(WITH_CXX AND EXISTS "${work}/consumer_cpp")
  execute_process(
    COMMAND ${EMULATOR} "${work}/consumer_cpp"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE out)
  if(NOT rc EQUAL 0)
    message("${out}")
    message(FATAL_ERROR "the C++ consumer compiles but does not run")
  endif()
  message("${out}")
endif()

# Built as C23 with -Werror, every result checked (tests/consumer).
if(EXISTS "${work}/consumer_nodiscard")
  execute_process(
    COMMAND ${EMULATOR} "${work}/consumer_nodiscard"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE out)
  if(NOT rc EQUAL 0)
    message("${out}")
    message(FATAL_ERROR "the C23 consumer compiles but does not run")
  endif()
  message("${out}")
endif()

# The path with no CMake: a plain -I against the install prefix, which
# is where nothing hands over the feature definitions and where the
# defaults used to win. A consumer who disagrees with the library about
# CF_WITH_REAL has a different sizeof for cf_value, so this is checked
# at compile time and again at run time - a header can say one thing
# while the archive was built from another.
# The installed library as a consumer links it: the archive of a static
# build, or -l and a run-time path for a shared one, which installs no
# archive and which the program would not find without being told.
if(EXISTS "${prefix}/lib/libconfigforge.a")
  set(installed_lib "${prefix}/lib/libconfigforge.a")
else()
  set(installed_lib -L${prefix}/lib -lconfigforge -Wl,-rpath,${prefix}/lib)
endif()
execute_process(
  COMMAND
    ${link_c} -std=c89 -pedantic ${werror} -I "${prefix}/include"
    -DCF_EXPECT_REAL=${EXPECT_REAL} -DCF_EXPECT_JSON=${EXPECT_JSON} -o
    "${work}/options" "${SRC}/tests/consumer/options.c" ${installed_lib}
    ${YAML_LIB} ${XML_LIB} ${ZLIB_LIB} ${ZSTD_LIB} ${LZMA_LIB} ${LZ4_LIB} ${SQLITE_LIB} ${PREFS_LIB}
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE out)
if(NOT rc EQUAL 0)
  message("${out}")
  message(
    FATAL_ERROR "the installed headers disagree with the installed library")
endif()

# A program does not see the internal tier of the installed headers
# (D-88): the same source the unit test compiles must fail here, naming
# the function.
execute_process(
  COMMAND ${compile_c} -std=c89 -c -o "${work}/fenced.o"
          "${SRC}/lib/config/tests/fenced.c" -I "${prefix}/include"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE out)
if(rc EQUAL 0 OR NOT out MATCHES "cf_ks_count")
  message("${out}")
  message(
    FATAL_ERROR "a program sees the internal tier of the installed headers")
endif()

execute_process(
  COMMAND ${EMULATOR} "${work}/options"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE out)
message("${out}")
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "the installed headers and library disagree at run time")
endif()

# The path for a build that is not CMake: pkg-config, from the installed
# .pc file and nothing else. Skipped where there is no pkg-config.
find_program(PKG_CONFIG_EXE pkg-config)
if(PKG_CONFIG_EXE)
  file(GLOB_RECURSE pcs "${prefix}/*/configforge.pc")
  if(NOT pcs)
    message(FATAL_ERROR "no configforge.pc was installed")
  endif()
  list(GET pcs 0 pc)
  get_filename_component(pcdir "${pc}" DIRECTORY)
  # A dependency configforge.pc requires by version (libfyaml >= 0.9.1,
  # D-62) is looked for where the build found it, first: pkg-config would
  # otherwise take the system's, which may be the older one it refuses.
  set(pcpath "${pcdir}")
  set(dep_rpath "")
  if(DEFINED YAML_LIB AND NOT YAML_LIB STREQUAL "")
    get_filename_component(yamldir "${YAML_LIB}" DIRECTORY)
    if(EXISTS "${yamldir}/pkgconfig")
      set(pcpath "${pcdir}:${yamldir}/pkgconfig")
    endif()
    if(YAML_LIB MATCHES "\\.(so|dylib)(\\.[0-9.]+)?$")
      set(dep_rpath "-Wl,-rpath,${yamldir}")
    endif()
  endif()
  set(pc_env "PKG_CONFIG_PATH=${pcpath}")
  if(CROSS)
    # Use the staged package and the target dependency's metadata. The
    # compiler searches its sysroot for system libraries; pkg-config must
    # neither select host metadata nor prepend the sysroot to our stage.
    list(APPEND pc_env "PKG_CONFIG_LIBDIR=" "PKG_CONFIG_SYSROOT_DIR=")
  endif()
  execute_process(
    COMMAND ${CMAKE_COMMAND} -E env ${pc_env} ${PKG_CONFIG_EXE} --cflags --libs
            --static configforge
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE flags
    ERROR_VARIABLE err
    OUTPUT_STRIP_TRAILING_WHITESPACE)
  if(NOT rc EQUAL 0)
    message("${err}")
    message(FATAL_ERROR "pkg-config does not understand configforge.pc")
  endif()
  separate_arguments(flags UNIX_COMMAND "${flags}")
  execute_process(
    COMMAND ${link_c} -std=c89 -pedantic ${werror} -o "${work}/consumer_pc"
            "${SRC}/tests/consumer/consumer.c" ${flags} ${dep_rpath}
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE out)
  if(NOT rc EQUAL 0)
    message("${out}")
    message(FATAL_ERROR "a consumer cannot build from what pkg-config says")
  endif()
  # Run as a user of a shared build in a private prefix runs it: with the
  # loader told where the library is. The link is left as pkg-config
  # said, which is the thing under test.
  get_filename_component(libdir "${pcdir}" DIRECTORY)
  execute_process(
    COMMAND ${CMAKE_COMMAND} -E env LD_LIBRARY_PATH=${libdir}
            DYLD_LIBRARY_PATH=${libdir} ${EMULATOR} "${work}/consumer_pc"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE out)
  if(NOT rc EQUAL 0)
    message("${out}")
    message(FATAL_ERROR "the pkg-config consumer builds but does not run")
  endif()
  # The serialization library's own file, the same program built from
  # it: no SQLite in its list, and not libconfigforge.
  file(GLOB_RECURSE spcs "${prefix}/*/configforge_serialize.pc")
  if(NOT spcs)
    message(FATAL_ERROR "no configforge_serialize.pc was installed")
  endif()
  execute_process(
    COMMAND ${CMAKE_COMMAND} -E env ${pc_env} ${PKG_CONFIG_EXE} --cflags --libs
            --static configforge_serialize
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE sflags
    ERROR_VARIABLE err
    OUTPUT_STRIP_TRAILING_WHITESPACE)
  if(NOT rc EQUAL 0)
    message("${err}")
    message(
      FATAL_ERROR "pkg-config does not understand configforge_serialize.pc")
  endif()
  if(sflags MATCHES "sqlite3|-lconfigforge( |$)")
    message(FATAL_ERROR "configforge_serialize.pc says: ${sflags}")
  endif()
  separate_arguments(sflags UNIX_COMMAND "${sflags}")
  execute_process(
    COMMAND ${link_c} -std=c89 -pedantic ${werror} -o "${work}/serialize_pc"
            "${SRC}/tests/consumer/serialize.c" ${sflags} ${dep_rpath}
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE out)
  if(NOT rc EQUAL 0)
    message("${out}")
    message(FATAL_ERROR "serialize.c does not build from what pkg-config says")
  endif()
  execute_process(
    COMMAND ${CMAKE_COMMAND} -E env LD_LIBRARY_PATH=${libdir}
            DYLD_LIBRARY_PATH=${libdir} ${EMULATOR} "${work}/serialize_pc"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE out)
  if(NOT rc EQUAL 0 OR NOT out MATCHES "${serialize_says}")
    message("${out}")
    message(FATAL_ERROR "the pkg-config serialization program does not run")
  endif()
  message("install gate: pkg-config works")
endif()

message("install gate: clean")
