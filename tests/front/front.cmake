# Runs the front door, `configforge <command>`, and asserts what it
# prints and the exit code it returns: its own command line, the name
# rule that keeps it from running a path, and that the programs it
# runs get their arguments whole and their exit code passed back.
#
#   -DFRONT=<the program>  -DHAVE_DOCTOR=<ON|OFF>  -DHAVE_GEN=<ON|OFF>
#   -DHAVE_CODEC=<ON|OFF> -DHAVE_JSON=<ON|OFF>
#   -DUNIX_HOST=<0|1>
#   -DWORK=<a directory of its own>
#
# Run from where Doctor's fixtures are written.

# front_case(<exit> <stdout regex or -> <stderr regex or -> <args>...)
function(front_case expect_rc out_re err_re)
  execute_process(
    COMMAND ${FRONT} ${ARGN}
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
  front_check(
    "${expect_rc}"
    "${out_re}"
    "${err_re}"
    "${rc}"
    "${out}"
    "${err}"
    "${ARGN}")
endfunction()

# front_check(<exit> <stdout regex> <stderr regex> <rc> <out> <err> <args>)
# fails the run when what front_case saw differs from what it expected.
function(
  front_check
  expect_rc
  out_re
  err_re
  rc
  out
  err
  what)
  set(shown "configforge ${what}\nexit ${rc}\nstdout:\n${out}\nstderr:\n${err}")
  if(NOT rc EQUAL expect_rc)
    message(FATAL_ERROR "expected exit ${expect_rc}\n${shown}")
  endif()
  if(NOT out_re STREQUAL "-" AND NOT out MATCHES "${out_re}")
    message(FATAL_ERROR "stdout does not match '${out_re}'\n${shown}")
  endif()
  if(NOT err_re STREQUAL "-" AND NOT err MATCHES "${err_re}")
    message(FATAL_ERROR "stderr does not match '${err_re}'\n${shown}")
  endif()
endfunction()

# 1. The version.
front_case(0 "^ConfigForge [0-9]+\\.[0-9]+\\.[0-9]+\n$" - --version)

# 2. The help: on stdout when asked for, on stderr when it is not.
front_case(0 "configforge doctor" - help)
front_case(0 "configforge doctor" - --help)
front_case(0 "configforge combine" - help)
front_case(0 "configforge doctor" - -h)
front_case(2 - "configforge doctor")

# 3. A command that is not there.
front_case(2 - "'nosuch' is not a configforge command" nosuch)

# 4. A name is lower case letters, digits and hyphens, so that no path
#    and no option is ever run.
front_case(2 - "is not a command name" ../doctor)
front_case(2 - "is not a command name" Doctor)
front_case(2 - "is not a command name" /bin/sh)
front_case(2 - "is not a command name" -x)

if(HAVE_DOCTOR)
  # 5. A program it runs.
  front_case(
    0
    "^ConfigForge Doctor"
    -
    doctor
    --version)

  # 6. Its exit code passes through.
  front_case(
    1
    -
    -
    doctor
    lint
    cf_fx_leak.json)

  # 7. An argument with spaces arrives whole.
  front_case(
    2
    -
    "'no such key' is not in"
    doctor
    explain
    cf_fx_prod.json
    "no such key")

  # 8. A quote and a trailing backslash arrive as written.
  front_case(
    2
    -
    "'a\"b\\\\' is not in"
    doctor
    explain
    cf_fx_prod.json
    "a\"b\\")
endif()

# 8a. A program's help: exit 0 on stdout when it is asked for, else on stderr.
foreach(tool doctor gen codec)
  string(TOUPPER ${tool} have)
  if(HAVE_${have})
    front_case(0 "configforge ${tool}" "^$" ${tool} --help)
    front_case(0 "configforge ${tool}" "^$" ${tool} -h)
    front_case(2 "^$" "configforge ${tool}" ${tool})
  endif()
endforeach()

# 8b. The contract's program.
if(HAVE_GEN)
  front_case(
    0
    "^ConfigForge gen"
    -
    gen
    --version)
endif()

# 8c. The serialization library's program. It lists the formats the build
# has, one a row ("json   .json, ..."), whichever they are.
if(HAVE_CODEC)
  # The codec's commands that need no "codec" before them (D-257).
  front_case(2 - "codec: combine <file> <file>" combine)
  front_case(2 - "codec: split <file> --part" split)
  front_case(2 - "codec: convert <file> --to" convert)
endif()

if(HAVE_CODEC)
  front_case(
    0
    "(^|\n)[a-z0-9]+ +\\.[a-z0-9]+"
    -
    codec
    formats)
endif()
if(HAVE_CODEC AND HAVE_JSON)
  # A refusal names its reason, severity and weakness (K-6b).
  string(REPEAT "{\"a\":" 40 nest)
  file(WRITE ${WORK}/deep.json "${nest}1")
  front_case(
    1
    -
    "reason: depth"
    codec
    dump
    ${WORK}/deep.json)
endif()

# 9. A program on the PATH and not beside the front door.
if(UNIX_HOST)
  file(REMOVE_RECURSE ${WORK})
  file(WRITE ${WORK}/src/configforge-hello
       "#!/bin/sh\necho \"hello $*\"\nexit 3\n")
  file(
    COPY ${WORK}/src/configforge-hello
    DESTINATION ${WORK}/path
    FILE_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
  execute_process(
    COMMAND ${CMAKE_COMMAND} -E env "PATH=${WORK}/path:$ENV{PATH}" ${FRONT}
            hello a b
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
  front_check(
    3
    "hello a b"
    -
    "${rc}"
    "${out}"
    "${err}"
    "hello a b")
endif()

# Standard output that takes nothing is exit 2.
if(UNIX_HOST AND EXISTS "/dev/full")
  foreach(arg --version --help)
    execute_process(
      COMMAND ${FRONT} ${arg}
      OUTPUT_FILE "/dev/full"
      RESULT_VARIABLE rc
      ERROR_VARIABLE err)
    if(NOT rc STREQUAL "2" OR NOT err MATCHES "standard output")
      message(FATAL_ERROR "configforge ${arg} > /dev/full: exit ${rc}\n${err}")
    endif()
  endforeach()
endif()
