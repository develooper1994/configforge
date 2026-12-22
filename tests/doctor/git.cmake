# The git config adapter: git's own origins in, a report out, and every
# Doctor command working on it unchanged.

set(work "${CMAKE_CURRENT_BINARY_DIR}")

# What `git config --list --show-origin --show-scope` prints, written
# here rather than taken from the machine running the test, whose git
# configuration is nobody's business and changes under it.
file(
  WRITE "${work}/git_list.txt"
  "system\tfile:/etc/gitconfig\tcore.autocrlf=input\n"
  "global\tfile:/home/u/.gitconfig\tuser.name=Someone\n"
  "global\tfile:/home/u/.gitconfig\tcore.autocrlf=false\n"
  "global\tfile:/home/u/.gitconfig\turl.https://example.com/.insteadof=ex:\n"
  "local\tfile:.git/config\tcore.bare\n"
  "local\tfile:.git/config\tcore.autocrlf=true\n"
  "command\tcommand line:\tuser.name=Override\n")

execute_process(
  COMMAND ${DOCTOR} import-git
  WORKING_DIRECTORY "${work}"
  INPUT_FILE "${work}/git_list.txt"
  OUTPUT_FILE "${work}/git_blind.json"
  ERROR_VARIABLE err
  RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "import-git failed: ${err}")
endif()
# A key with a URL in it cannot be a report key; it is counted aloud
# rather than mangled into one that might collide with another.
if(NOT err MATCHES "1 key\\(s\\) left out")
  message(
    FATAL_ERROR "the key that could not be carried was not reported: ${err}")
endif()

execute_process(
  COMMAND ${DOCTOR} dump git_blind.json
  WORKING_DIRECTORY "${work}"
  OUTPUT_VARIABLE out
  RESULT_VARIABLE rc)
message("${out}")
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "the adapter's report does not load")
endif()
# Git's precedence: the command line over local over global over system.
if(NOT out MATCHES "user.name[^\n]*\n  command [^\n]*selected")
  message(FATAL_ERROR "the command line should win user.name")
endif()
if(NOT out MATCHES "core.autocrlf[^\n]*\n  local [^\n]*selected")
  message(FATAL_ERROR "the repository should win core.autocrlf")
endif()
if(out MATCHES "Someone|Override")
  message(FATAL_ERROR "a blind report carried a value")
endif()

# The rules run on it as on any report: here the system file and the
# user's both win nothing.
execute_process(
  COMMAND ${DOCTOR} lint git_blind.json
  WORKING_DIRECTORY "${work}"
  OUTPUT_VARIABLE out
  RESULT_VARIABLE rc)
message("${out}")
if(NOT out MATCHES "CFD010[^\n]*system")
  message(FATAL_ERROR "a scope that wins nothing was not reported")
endif()

# With --full the values are there, and nothing claims to be secret.
execute_process(
  COMMAND ${DOCTOR} import-git --full
  WORKING_DIRECTORY "${work}"
  INPUT_FILE "${work}/git_list.txt"
  OUTPUT_FILE "${work}/git_full.json"
  ERROR_QUIET)
execute_process(
  COMMAND ${DOCTOR} explain git_full.json user.name
  WORKING_DIRECTORY "${work}"
  OUTPUT_VARIABLE out)
message("${out}")
if(NOT out MATCHES "Override" OR out MATCHES "sensitive")
  message(FATAL_ERROR "a full import should carry values and no sensitivity")
endif()

# Output it was not written for is refused, not guessed at.
file(WRITE "${work}/git_bad.txt" "user.name=no scope or origin\n")
execute_process(
  COMMAND ${DOCTOR} import-git
  WORKING_DIRECTORY "${work}"
  INPUT_FILE "${work}/git_bad.txt"
  OUTPUT_QUIET
  ERROR_VARIABLE err
  RESULT_VARIABLE rc)
if(NOT rc EQUAL 2 OR NOT err MATCHES "stdin:1")
  message(FATAL_ERROR "unrecognised input should be refused with its line")
endif()

# sh(<name> <script>): the script among the reports, Doctor as $1; exit 0.
function(sh name script)
  execute_process(
    COMMAND sh -c "${script}" sh "${DOCTOR}"
    WORKING_DIRECTORY "${work}"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
  if(NOT rc STREQUAL "0")
    message(FATAL_ERROR "${name}: exit ${rc}\n${out}\n${err}")
  endif()
endfunction()

# Standard output that takes nothing is exit 2, whatever the command found.
# A shell command is one string, however long.
# cmake-lint: disable=C0301
if(CMAKE_HOST_UNIX AND EXISTS "/dev/full")
  foreach(
    args
    "dump git_blind.json"
    "explain git_blind.json user.name"
    "diff git_blind.json git_full.json"
    "history git_blind.json git_full.json"
    "blame user.name git_blind.json git_full.json"
    "drift git_blind.json git_full.json"
    "lint git_blind.json"
    "lint git_blind.json --format sarif"
    "--version"
    "import-git < git_list.txt")
    sh("${args} > /dev/full"
       "\"$1\" ${args} > /dev/full 2> git_said; test $? = 2 && grep -q 'standard output' git_said"
    )
  endforeach()
  file(REMOVE "${work}/git_said")
endif()

# Input that cannot be read is not an empty one.
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
  foreach(adapter git spring dotnet systemd)
    sh("import-${adapter} < a directory"
       "out=$(\"$1\" import-${adapter} < . 2>&1); test $? = 2 && echo \"$out\" | grep -q 'cannot read standard input'"
    )
  endforeach()
endif()

message("doctor git adapter: clean")
