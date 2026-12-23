# The bounded proofs (docs/Safety.md): each tests/proofs/proof_*.c
# under CBMC, with the checks a memory or arithmetic error would fail -
# bounds, pointers, signed overflow, every loop unwound far enough that
# no execution is left out (an assertion says so, or the proof fails).
#
#   cmake -DSRC=<repo> -DSTAGED=<build>/staged/include [-DUNWIND=48]
#         -P scripts/check/proofs.cmake
#
# Each harness says which library sources it proves, on a line
#   cbmc-sources: lib/numeric/src/numeric.c lib/port/src/port.c
# or on several, each with that word first, and, when it needs one, the build
# options it is proved with, on a line
#   cbmc-defines: CF_BLOB_FIRST_CAP=16
# and what CBMC is run with in place of `--unwind UNWIND`, when every loop
# unwound as far as the longest is too much, on a line
#   cbmc-options: --unwind 9 --unwindset cf_vfmt.0:120
cmake_minimum_required(VERSION 3.10)

if(NOT DEFINED SRC
   OR NOT DEFINED STAGED
   OR NOT EXISTS "${STAGED}/configforge/configforge.h")
  message(FATAL_ERROR "proofs: SRC must name the repository and STAGED the "
                      "build's staged headers")
endif()
if(NOT DEFINED UNWIND)
  set(UNWIND 48)
endif()
find_program(CBMC_EXE cbmc)
if(NOT CBMC_EXE)
  message(FATAL_ERROR "proofs: no cbmc")
endif()

file(GLOB harnesses "${SRC}/tests/proofs/proof_*.c")
set(bad 0)
foreach(h ${harnesses})
  get_filename_component(name "${h}" NAME_WE)
  file(STRINGS "${h}" line REGEX "cbmc-sources:")
  string(REGEX REPLACE "[^;]*cbmc-sources:[ \t]*" "" line "${line}")
  string(REPLACE ";" " " line "${line}")
  string(REGEX REPLACE "[ \t]*\\*/.*" "" line "${line}")
  separate_arguments(rel UNIX_COMMAND "${line}")
  file(STRINGS "${h}" dline REGEX "cbmc-defines:")
  string(REGEX REPLACE ".*cbmc-defines:[ \t]*" "" dline "${dline}")
  string(REGEX REPLACE "[ \t]*\\*/.*" "" dline "${dline}")
  separate_arguments(defs UNIX_COMMAND "${dline}")
  set(defines "")
  foreach(d ${defs})
    list(APPEND defines "-D${d}")
  endforeach()
  file(STRINGS "${h}" oline REGEX "cbmc-options:")
  string(REGEX REPLACE ".*cbmc-options:[ \t]*" "" oline "${oline}")
  string(REGEX REPLACE "[ \t]*\\*/.*" "" oline "${oline}")
  separate_arguments(options UNIX_COMMAND "${oline}")
  if(NOT options)
    set(options --unwind ${UNWIND})
  endif()
  set(sources "")
  foreach(r ${rel})
    list(APPEND sources "${SRC}/${r}")
  endforeach()
  execute_process(
    COMMAND
      ${CBMC_EXE} "${h}" ${sources} -I "${STAGED}" -DCF_INTERNAL_API=1 ${defines}
      --bounds-check --pointer-check --signed-overflow-check --div-by-zero-check
      --undefined-shift-check ${options} --unwinding-assertions
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE out)
  if(rc EQUAL 0)
    message("proof ${name}: VERIFICATION SUCCESSFUL")
  else()
    string(REGEX MATCHALL "\\[[^\n]*\\] [^\n]*FAILURE" failures "${out}")
    message("VIOLATION: ${name} is not proven")
    foreach(f ${failures})
      message("  ${f}")
    endforeach()
    if(NOT failures)
      message("${out}")
    endif()
    set(bad 1)
  endif()
endforeach()
if(bad)
  message(FATAL_ERROR "proofs failed")
endif()
