# `configforge alias` (C-45): names of the user's for commands of ours.
#
#   -DFRONT=<the program>  -DHAVE_CODEC=<ON|OFF>  -DWORK=<a directory of its own>

cmake_minimum_required(VERSION 3.10)

if(NOT HAVE_CODEC)
  message(STATUS "skipped: needs configforge-codec")
  return()
endif()

file(REMOVE_RECURSE ${WORK})
file(MAKE_DIRECTORY ${WORK}/here)
set(ENV{HOME} ${WORK})
set(ENV{APPDATA} ${WORK})
set(ENV{XDG_CONFIG_HOME} ${WORK})
if(CMAKE_HOST_APPLE)
  set(kept "${WORK}/Library/Application Support/configforge/aliases")
else()
  set(kept "${WORK}/configforge/aliases")
endif()

# al(<expected-exit> <stdout exactly or -> <stderr regex or -> <args>...)
function(al rc out err_re)
  execute_process(
    COMMAND ${FRONT} ${ARGN}
    WORKING_DIRECTORY ${WORK}/here
    RESULT_VARIABLE got
    OUTPUT_VARIABLE stdout
    ERROR_VARIABLE stderr)
  string(REPLACE "\r" "" stdout "${stdout}")
  string(REPLACE "\r" "" stderr "${stderr}")
  if(NOT got EQUAL rc
     OR (NOT out STREQUAL "-" AND NOT stdout STREQUAL out)
     OR (NOT err_re STREQUAL "-" AND NOT stderr MATCHES "${err_re}"))
    message(
      FATAL_ERROR
        "configforge ${ARGN}: expected exit ${rc}, '${out}', '${err_re}'\nexit ${got}\n${stdout}\n${stderr}"
    )
  endif()
endfunction()

# is(<text>): what the file of aliases holds.
function(is text)
  file(READ "${kept}" have)
  if(NOT have STREQUAL text)
    message(FATAL_ERROR "the aliases are\n${have}\nand not\n${text}")
  endif()
endfunction()

file(WRITE ${WORK}/here/a.json "{\"a\": 1}\n")

# None yet, and none made by asking.
al(0 "" "-" alias list)
al(2 "" "'tj' is not a configforge command" tj a.json)
if(EXISTS "${kept}")
  message(FATAL_ERROR "a file of aliases was made by reading it")
endif()

# Set, used, changed in its place, and removed. The arguments are whole.
al(0 "" "-" alias set tj -- convert --to json --compact)
al(0 "" "-" alias set pt -- patch a.json --set-text "/a=x y\"\\z" --compact)
al(0 "" "-" alias set ck -- codec check --as json)
al(0
   "tj = convert --to json --compact\npt = patch a.json --set-text \"/a=x y\\\"\\\\z\" --compact\nck = codec check --as json\n"
   "-"
   alias
   list)
al(0 "{\"a\":1}" "-" tj a.json)
al(0 "a.json: ok\n" "-" ck a.json)
al(0 "" "-" alias set pt -- patch a.json --set-text "/a=x y\"\\z")
al(0 "{\n  \"a\": \"x y\\\"\\\\z\",\n  \"b\": 2\n}\n" "-" pt --set /b=2)
al(0 "" "-" alias remove pt)
al(2 "" "no alias is called 'pt'" alias remove pt)
is("tj\n\tconvert\n\t--to\n\tjson\n\t--compact\nck\n\tcodec\n\tcheck\n\t--as\n\tjson\n")

# An option that is given once is not given twice, silently or not.
al(2 "" "the alias 'ck' gives --as itself" ck a.json --as yaml)

# No command is hidden, and an alias is of a command of ours, not of an alias.
foreach(name doctor codec gen diff query combine split patch select redact convert alias help)
  al(2 "" "'${name}' is a command already" alias set ${name} -- codec)
endforeach()
al(2 "" "'ck' is no command of ConfigForge" alias set two -- ck)
al(2 "" "'sh' is no command of ConfigForge" alias set two -- sh -c true)
al(2 "" "is not a command name" alias set ../x -- codec)
al(2 "" "alias set <name> --" alias set two codec)
al(2 "" "alias set <name> --" alias)
al(2 "" "alias set <name> --" alias list more)

# A file written by hand: comments stay, and one that is wrong is named by its line and
# stops nothing else. An alias of an alias, or of another program, is not run.
file(WRITE "${kept}" "# mine\n\nck\n\tcodec\n\tcheck\nsh\n\tsh\ntwo\n\tck\n")
al(0 "a.json: ok\n" "-" ck a.json)
al(2 "" "'sh', which is no command of ConfigForge" sh a.json)
al(2 "" "'ck', which is no command of ConfigForge" two a.json)
al(0 "" "-" alias remove sh)
is("# mine\n\nck\n\tcodec\n\tcheck\ntwo\n\tck\n")
file(WRITE "${kept}" "# mine\nck codec\n")
al(2 "" "line 2 of the aliases" ck a.json)
al(2 "" "line 2 of the aliases" alias list)
al(2 "" "line 2 of the aliases" alias set tj -- codec)
is("# mine\nck codec\n")
al(0 "a.json: ok\n" "-" codec check a.json)

# One that cannot be opened is not an empty one, and a file is the user's alone or as it
# was made; a link to a file that is not there yet stays a link.
find_program(SH sh)
if(CMAKE_HOST_UNIX AND SH)
  function(sh what)
    execute_process(COMMAND ${SH} -c "${what}" sh "${kept}" RESULT_VARIABLE rc)
    if(NOT rc EQUAL 0)
      message(FATAL_ERROR "not so: ${what}")
    endif()
  endfunction()
  sh("rm \"$1\" && ln -s aliases \"$1\"")
  al(2 "" "the file of aliases cannot be read" alias list)
  al(2 "" "the file of aliases cannot be read" alias set tj -- codec)
  sh("test -h \"$1\" && rm \"$1\"")
  al(0 "" "-" alias set tj -- codec)
  sh("ls -l \"$1\" | grep -q '^-rw-------'")
  sh("chmod 640 \"$1\"")
  al(0 "" "-" alias set tk -- codec)
  sh("ls -l \"$1\" | grep -q '^-rw-r-----'")
  sh("rm \"$1\" && ln -s not-there-yet \"$1\"")
  al(0 "" "-" alias set tj -- codec)
  sh("test -h \"$1\"")
  is("tj\n\tcodec\n")
  # What it names cannot be made: that is said, and the link is still there.
  sh("rm \"$1\" && ln -s no-such-directory/aliases \"$1\"")
  al(2 "" "cannot write" alias set tj -- codec)
  sh("test -h \"$1\" && rm \"$1\"")
  # Root's change of a user's file leaves it the user's.
  execute_process(COMMAND id -u OUTPUT_VARIABLE uid OUTPUT_STRIP_TRAILING_WHITESPACE)
  if("${uid}" STREQUAL "0")
    al(0 "" "-" alias set tj -- codec)
    sh("chown 65534:65533 \"$1\"")
    al(0 "" "-" alias set tk -- codec)
    sh("ls -ln \"$1\" | grep -q '65534 *65533'")
  endif()
endif()

# On Windows a link stays one too, where the user may make one.
if(CMAKE_HOST_WIN32)
  file(REMOVE "${kept}")
  file(WRITE "${kept}.real" "ck\n\tcodec\n\tcheck\n")
  execute_process(
    COMMAND ${CMAKE_COMMAND} -E create_symlink "${kept}.real" "${kept}"
    RESULT_VARIABLE rc
    OUTPUT_QUIET ERROR_QUIET)
  if(rc EQUAL 0 AND IS_SYMLINK "${kept}")
    al(0 "" "-" alias set tj -- codec)
    if(NOT IS_SYMLINK "${kept}")
      message(FATAL_ERROR "the link to the file of aliases was written over")
    endif()
    file(READ "${kept}.real" text)
    if(NOT text MATCHES "tj\n\tcodec\n")
      message(FATAL_ERROR "what the link names has not the alias\n${text}")
    endif()
    file(REMOVE "${kept}.real")
    al(2 "" "cannot write" alias set tk -- codec)
    if(NOT IS_SYMLINK "${kept}")
      message(FATAL_ERROR "the link that leads nowhere was written over")
    endif()
  endif()
endif()

# One in the directory it runs in is no file of the user's.
file(REMOVE "${kept}")
file(WRITE ${WORK}/here/aliases "ck\n\tcodec\n\tcheck\n")
file(WRITE ${WORK}/here/configforge/aliases "ck\n\tcodec\n\tcheck\n")
set(ENV{XDG_CONFIG_HOME} .)
set(ENV{APPDATA} .)
al(2 "" "'ck' is not a configforge command" ck a.json)
