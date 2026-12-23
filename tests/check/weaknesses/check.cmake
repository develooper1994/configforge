# The weaknesses of docs/compliance/Cwe.md that the compiler refuses: each
# planted in a file of its own and compiled with the project's flags (D-32),
# beside the same file without it, which has to compile.
#
#   -DCC=<compiler>  -DCC_ID=<its CMake id>  -DFLAGS=<cmake list>
#    -DBIN=<a directory of its own>
cmake_minimum_required(VERSION 3.10)
if(NOT CC_ID MATCHES "^(GNU|Clang|AppleClang)$" OR NOT FLAGS MATCHES
                                                   "(^|;)-Werror(;|$)")
  message("check.weaknesses: not GCC or Clang with -Werror, skipped")
  return()
endif()
file(REMOVE_RECURSE "${BIN}")
file(MAKE_DIRECTORY "${BIN}")

function(weakness_compile var)
  execute_process(
    COMMAND "${CC}" ${ARGN} -c "${BIN}/case.c" -o "${BIN}/case.o"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE out)
  if(rc EQUAL 0)
    set(out "")
  elseif(out STREQUAL "")
    set(out "exit ${rc}")
  endif()
  set(${var}
      "${out}"
      PARENT_SCOPE)
endfunction()

# weakness(<id> <regex of the warnings' names> <flag> <weak> <sound>)
function(
  weakness
  id
  names
  flag
  weak
  sound)
  file(WRITE "${BIN}/case.c" "extern int cf_empty;\n")
  weakness_compile(said -Werror "${flag}")
  if(NOT said STREQUAL "")
    message("check.weaknesses: ${id}: this compiler has no ${flag}, skipped")
    return()
  endif()
  file(WRITE "${BIN}/case.c" "${sound}\n")
  weakness_compile(said ${FLAGS})
  if(NOT said STREQUAL "")
    message(FATAL_ERROR "${id}: the sound code is refused:\n${said}")
  endif()
  file(WRITE "${BIN}/case.c" "${weak}\n")
  weakness_compile(said ${FLAGS})
  if(NOT said MATCHES "\\[-Werror[=,](-W)?(${names})")
    message(FATAL_ERROR "${id}: ${flag} does not refuse it:\n${said}")
  endif()
endfunction()

set(head "int f(int a, int b);\nint f(int a, int b) {\n")
set(kinds "enum k { K_ONE, K_TWO };\nint f(enum k k);\nint f(enum k k) {\n")
string(APPEND kinds "    int r = 0;\n    switch (k) {\n")
string(APPEND kinds "    case K_ONE:\n        r = 1;\n        break;\n")

weakness(
  CWE-478
  "switch"
  -Wswitch-enum
  "${kinds}    }\n    return r;\n}"
  "${kinds}    case K_TWO:\n        break;\n    }\n    return r;\n}")
weakness(
  CWE-482
  "unused-value|unused-comparison"
  -Wunused-value
  "${head}    a == b;\n    return a;\n}"
  "${head}    a = b;\n    return a;\n}")
weakness(
  CWE-483
  "misleading-indentation"
  -Wmisleading-indentation
  "${head}    if (a > b)\n        a = b;\n        b = 0;\n    return a + b;\n}"
  "${head}    if (a > b) {\n        a = b;\n        b = 0;\n    }\n    return a + b;\n}"
)
weakness(
  CWE-484
  "implicit-fallthrough"
  -Wimplicit-fallthrough
  "${head}    switch (a) {\n    case 1:\n        b = 2;\n    case 2:\n        b += 3;\n        break;\n    default:\n        break;\n    }\n    return b;\n}"
  "${head}    switch (a) {\n    case 1:\n        b = 2;\n        break;\n    case 2:\n        b += 3;\n        break;\n    default:\n        break;\n    }\n    return b;\n}"
)
weakness(
  CWE-783
  "parentheses"
  -Wparentheses
  "${head}    return a & b == 1;\n}"
  "${head}    return (a & b) == 1;\n}")
file(REMOVE_RECURSE "${BIN}")
