# The amalgamation is a distribution form, so it is built and run on
# every commit rather than generated at release time and hoped over.
# It also catches the one class of error that only a single translation
# unit can have: two static functions in different files sharing a name.
# Warnings are errors unless the build said otherwise (CF_WERROR): the
# Portable C Compiler warns at the C library's own headers.
set(werror -Werror)
if(DEFINED WERROR AND NOT WERROR)
  set(werror "")
endif()

# These commands run outside CMake's target build and CTest's emulator.
set(sysroot_flag "")
if(SYSROOT)
  set(sysroot_flag "--sysroot=${SYSROOT}")
endif()

# How the build is threaded: one without atomics compiles only
# single-threaded (cf_port.h), and so does its amalgamation.
set(THREAD_DEFS "")
if(SINGLE)
  list(APPEND THREAD_DEFS "-DCF_SINGLE_THREADED=1")
endif()
if(PORTABLE)
  list(APPEND THREAD_DEFS "-DCF_FORCE_PORTABLE=1")
endif()
# The platform the library was built for, and the C library it lacks: the
# amalgamation has no build to choose them for it (K-11b).
if("${PLATFORM}" STREQUAL "none")
  list(APPEND THREAD_DEFS "-DCF_PLATFORM_NONE=1")
endif()
if(NO_STDIO)
  list(APPEND THREAD_DEFS "-DCF_NO_STDIO=1")
endif()
if(NO_STDLIB)
  list(APPEND THREAD_DEFS "-DCF_NO_STDLIB=1")
endif()

# These compiler invocations do not inherit the configured target's
# Winsock dependency.
set(platform_libs "")
if(WINDOWS AND NOT "${PLATFORM}" STREQUAL "none")
  list(APPEND platform_libs -lws2_32)
endif()

# A format that a build has unless told otherwise, the source tree's own defaults have
# too: they are what the amalgamation is compiled by.
file(STRINGS "${SRC}/cmake/ConfigForgeOptions.cmake" options
     REGEX "^option\\(CF_WITH_[A-Z0-9_]+ .* ON\\)")
file(READ "${SRC}/lib/port/include/configforge/cf_build_options.h" defaults)
file(READ "${SRC}/cmake/templates/cf_build_options.h.in" given)
list(LENGTH options count)
if(count LESS 30)
  message(FATAL_ERROR "amalgamation gate: ${count} options are read, not all")
endif()
foreach(line IN LISTS options)
  string(REGEX REPLACE "^option\\((CF_WITH_[A-Z0-9_]+) .*" "\\1" option "${line}")
  if(given MATCHES "#define ${option} "
     AND NOT defaults MATCHES "#define ${option} (1|CF_WITH_[A-Z]+)\n")
    message(FATAL_ERROR "amalgamation gate: ${option} is ON by default, and "
                        "lib/port/include/configforge/cf_build_options.h does not say so")
  endif()
endforeach()

find_package(
  Python3
  COMPONENTS Interpreter
  QUIET)
if(NOT Python3_Interpreter_FOUND)
  message("amalgamation gate: no python, skipped")
  return()
endif()

execute_process(
  COMMAND ${Python3_EXECUTABLE} "${SRC}/scripts/generate/amalgamate.py" "${SRC}"
          "${BIN}/amalgamation"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE out)
if(NOT rc EQUAL 0)
  message("${out}")
  message(FATAL_ERROR "amalgamation could not be generated")
endif()
message("${out}")

file(
  WRITE "${BIN}/amalgamation/smoke.c"
  "#include <configforge/configforge.h>
#include <stdio.h>
#include <string.h>
int main(int argc, char** argv)
{
    cf_error   err = CF_ERROR_INIT;
    cf_config* cfg;
    cf_i64     port;

    cfg = cf_app(\"amalg\", argc, argv, &err);
    if (cfg == NULL) { fputs(err.message, stderr); return 1; }
    port = cf_get_int(cfg, \"server.port\", 8080);
    cf_config_free(cfg);
    return (port == 8080) ? 0 : 1;
}
")
execute_process(
  COMMAND
    ${CC} ${sysroot_flag} -std=c89 -pedantic ${werror} -Wall -Wextra -Wshadow
    ${THREAD_DEFS} -I "${BIN}/amalgamation" -o "${BIN}/amalgamation/smoke"
    "${BIN}/amalgamation/smoke.c" "${BIN}/amalgamation/configforge.c"
    ${platform_libs}
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE out)

# pcc 1.2's preprocessor, re-reading a header its guard skips, writes a
# stray character into its output when the #include stands at some byte
# offsets of the file: every edit to the library moved them, and the gate
# failed or passed by where a line happened to fall. The amalgamation
# includes each system header once where it can (amalgamate.py), which
# leaves the few under an #if; for those the file is moved a comment at
# a time until pcc's preprocessor reads it whole. A real error fails at
# every offset, and is reported from the first.
if(NOT rc EQUAL 0 AND CC MATCHES "pcc")
  set(first "${out}")
  set(moved 0)
  while(NOT rc EQUAL 0 AND moved LESS 12)
    math(EXPR moved "${moved} + 1")
    file(READ "${BIN}/amalgamation/configforge.c" body)
    file(WRITE "${BIN}/amalgamation/configforge.c"
         "/* moved for pcc's preprocessor (GateAmalgamation.cmake) */\n${body}")
    execute_process(
      COMMAND
        ${CC} ${sysroot_flag} -std=c89 -pedantic ${werror} -Wall -Wextra
        -Wshadow ${THREAD_DEFS} -I "${BIN}/amalgamation" -o
        "${BIN}/amalgamation/smoke" "${BIN}/amalgamation/smoke.c"
        "${BIN}/amalgamation/configforge.c" ${platform_libs}
      RESULT_VARIABLE rc
      OUTPUT_VARIABLE out
      ERROR_VARIABLE out)
  endwhile()
  if(rc EQUAL 0)
    message("amalgamation gate: pcc's preprocessor read the file after "
            "${moved} line(s) were put before it")
  else()
    set(out "${first}")
  endif()
endif()
if(NOT rc EQUAL 0)
  message("${out}")
  message(FATAL_ERROR "the amalgamation does not compile as C89")
endif()

execute_process(COMMAND ${EMULATOR} "${BIN}/amalgamation/smoke"
                RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "the amalgamation compiles but does not work")
endif()

# Not under a sanitiser: the differential program links the instrumented
# library without the sanitiser runtime and fails, correctly. The
# amalgamation half is compiled fresh and uninstrumented, so it is only
# this comparison that does not apply there.
if(SANITIZE)
  message("amalgamation gate: clean (differential skipped under the "
          "sanitiser)")
  return()
endif()

# The options, built here from one value each rather than received as a
# pre-joined list of flags: a list of -D flags passed through a -D of
# its own arrives quoted in a way that depends on three layers agreeing,
# and when they did not the compiler saw CF_WITH_INI defined as
# something containing an equals sign. FEATURES names them, separated
# by '|' for the same reason; O_<name> is each one's value, L_<limit>
# each limit's. All of them: when only the formats were passed, the
# minimal preset compared a library built at 64-byte keys and without
# the emitter against an amalgamation built with neither difference.
set(DEFS "")
string(REPLACE "|" ";" features "${FEATURES}")
foreach(name ${features})
  set(value "${O_${name}}")
  if(NOT value)
    set(value 0)
  endif()
  list(APPEND DEFS "-DCF_WITH_${name}=${value}")
endforeach()
list(APPEND DEFS ${THREAD_DEFS})
foreach(lim CF_KEY_MAX CF_MESSAGE_MAX CF_PATH_MAX CF_MAX_DEPTH CF_STREAM_WINDOW)
  if(DEFINED L_${lim})
    list(APPEND DEFS "-D${lim}=${L_${lim}}")
  endif()
endforeach()

# A codec with a dependency (CF_WITH_YAML) needs its header
# to compile and its library to link, on both sides of the comparison.
set(DEP_INC "")
set(DEP_LIB "")
foreach(dep YAML ZLIB ZSTD LZMA LZ4 SQLITE)
  if(DEFINED ${dep}_INC AND NOT ${dep}_INC STREQUAL "")
    list(APPEND DEP_INC "-I${${dep}_INC}")
    list(APPEND DEP_LIB "${${dep}_LIB}")
  endif()
endforeach()
# macOS's user defaults: CoreFoundation, linked on both sides.
if(O_PREFERENCES
   AND DEFINED PREFS_LIB
   AND NOT PREFS_LIB STREQUAL "")
  list(APPEND DEP_LIB ${PREFS_LIB})
endif()
# Which of the YAML parsers, as the library was built (D-62, D-69). The
# amalgamation is one translation unit, so libfyaml's C11 header makes it
# C11; the library builds only yaml.c that way, and the comparison is of
# what the two compute, which the language version does not change.
set(amalg_std -std=c89)
if(YAML_FY)
  string(REPLACE "." ";" fy_min "${YAML_FY_MIN}")
  list(GET fy_min 0 fy_major)
  list(GET fy_min 1 fy_minor)
  list(GET fy_min 2 fy_patch)
  list(
    APPEND
    DEFS
    "-DCF_YAML_LIBFYAML=1"
    "-DCF_FYAML_MIN_MAJOR=${fy_major}"
    "-DCF_FYAML_MIN_MINOR=${fy_minor}"
    "-DCF_FYAML_MIN_PATCH=${fy_patch}")
  set(amalg_std -std=c11)
elseif(YAML_LY)
  list(APPEND DEFS "-DCF_YAML_LIBYAML=1")
endif()
# CoreFoundation's headers are not C89 either: with user defaults read,
# C99, unless libfyaml already made it C11.
if(O_PREFERENCES
   AND DEFINED PREFS_LIB
   AND NOT PREFS_LIB STREQUAL ""
   AND NOT amalg_std STREQUAL "-std=c11")
  set(amalg_std -std=c99)
endif()
# A dependency that is a shared library outside the loader's path (one
# under a prefix of its own, CMAKE_PREFIX_PATH) is found by the programs
# below only if they are told where.
set(dep_rpath "")
foreach(l ${DEP_LIB})
  if(l MATCHES "\\.(so|dylib)(\\.[0-9.]+)?$")
    get_filename_component(d "${l}" DIRECTORY)
    list(APPEND dep_rpath "-Wl,-rpath,${d}")
  endif()
endforeach()

# The two sides learn their options differently, on purpose. The library
# side gets the generated cf_build_options.h on its include path, which
# is exactly how an installed consumer learns them. The amalgamation has
# no generated header - it is meant to be compiled by whoever receives
# it - so its options arrive as -D.
#
# Without this the amalgamation would carry the source tree's defaults
# while the library was compiled with something else, and the two would
# be compared as though the difference were a defect rather than the
# point of having options.
#
# Compiling and running proves it is *a* library. This proves it is
# *the* library: the same program, built both ways, has to produce the
# same configuration. A source file left out of the generator's list, an
# X-macro inlined at the wrong point, two static functions that merged -
# all three have happened here, and a smoke test survives all three.
execute_process(
  COMMAND
    ${CC} ${sysroot_flag} ${amalg_std} ${DEFS} ${DEP_INC} -I
    "${BIN}/amalgamation" -o "${BIN}/amalgamation/digest_amalg"
    "${SRC}/tests/consumer/digest.c" "${BIN}/amalgamation/configforge.c"
    ${DEP_LIB} ${platform_libs} ${dep_rpath}
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE out)
if(NOT rc EQUAL 0)
  message("${out}")
  message(FATAL_ERROR "the differential program does not build against the "
                      "amalgamation")
endif()

# A shared library is found at run time only where the program is told
# to look: without this the shared build's program did not start.
set(rpath "")
if(LIB MATCHES "\\.(so|dylib)(\\.[0-9.]+)?$")
  get_filename_component(libdir "${LIB}" DIRECTORY)
  set(rpath "-Wl,-rpath,${libdir}")
endif()
execute_process(
  COMMAND
    ${CC} ${sysroot_flag} -std=c89 -I "${BIN}/generated" -I
    "${BIN}/staged/include" -o "${BIN}/amalgamation/digest_lib"
    "${SRC}/tests/consumer/digest.c" "${LIB}" ${DEP_LIB} ${platform_libs} ${rpath} ${dep_rpath}
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE out)
if(NOT rc EQUAL 0)
  message("${out}")
  message(FATAL_ERROR "the differential program does not build against the "
                      "library")
endif()

execute_process(
  COMMAND ${EMULATOR} "${BIN}/amalgamation/digest_amalg"
  OUTPUT_VARIABLE from_amalg
  RESULT_VARIABLE rc1)
execute_process(
  COMMAND ${EMULATOR} "${BIN}/amalgamation/digest_lib"
  OUTPUT_VARIABLE from_lib
  RESULT_VARIABLE rc2)
if(NOT rc1 EQUAL 0 OR NOT rc2 EQUAL 0)
  message(FATAL_ERROR "the differential program does not run")
endif()
if(NOT from_amalg STREQUAL from_lib)
  message("amalgamation:")
  message("${from_amalg}")
  message("library:")
  message("${from_lib}")
  message(FATAL_ERROR "the amalgamation is not the library")
endif()
message("${from_lib}")

message("amalgamation gate: clean, and identical to the library")

# A program may include <windows.h> and then the single file. That header defines plain
# words away (rpcndr.h: `#define small char`), so none of them may be a name here.
if("${CMAKE_HOST_SYSTEM_NAME}" STREQUAL "Linux"
   AND NOT WINDOWS
   AND NOT CC MATCHES "pcc|tcc")
  execute_process(
    COMMAND
      ${CC} ${sysroot_flag} -std=c89 -fsyntax-only ${THREAD_DEFS} -Dsmall=char
      -Dhyper=long -Dinterface=struct -Dnear= -Dfar= -DIN= -DOUT= -DOPTIONAL= -I
      "${BIN}/amalgamation" "${BIN}/amalgamation/configforge.c"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE out)
  if(NOT rc EQUAL 0)
    message("${out}")
    message(FATAL_ERROR "a name in the amalgamation is a macro of <windows.h>")
  endif()
endif()
