# D-118: run with -DGEN=<configforge-gen> -DWORK=<a directory of its own>.
file(MAKE_DIRECTORY "${WORK}")
set(SCHEMA "${CMAKE_CURRENT_LIST_DIR}/shells.schema.json")

function(shell_run name expected command)
  execute_process(
    COMMAND ${command} ${ARGN}
    WORKING_DIRECTORY "${WORK}"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
  if(NOT "${rc}" STREQUAL "${expected}")
    message(FATAL_ERROR "${name}: expected exit ${expected}, got ${rc}\n${err}")
  endif()
  set(shell_out
      "${out}"
      PARENT_SCOPE)
  set(shell_err
      "${err}"
      PARENT_SCOPE)
endfunction()

function(shell_syntax interpreter)
  if(NOT ${interpreter})
    message(
      STATUS "${interpreter} syntax check skipped: interpreter unavailable")
    return()
  endif()
  shell_run("${interpreter} syntax" 0 "${${interpreter}}" ${ARGN})
endfunction()

foreach(shell bash zsh fish powershell)
  set(golden "${CMAKE_CURRENT_LIST_DIR}/golden_${shell}.txt")
  set(script "${WORK}/myapp.${shell}")
  set(args
      "${GEN}"
      --schema
      "${SCHEMA}"
      --lang
      "${shell}")
  file(SHA256 "${golden}" expected_hash)
  foreach(run stdout repeat)
    execute_process(
      COMMAND ${args} --name myapp
      RESULT_VARIABLE rc
      OUTPUT_FILE "${script}"
      ERROR_VARIABLE err)
    if(NOT "${rc}" STREQUAL "0")
      message(FATAL_ERROR "${shell} ${run}: expected exit 0, got ${rc}\n${err}")
    endif()
    file(SHA256 "${script}" actual_hash)
    if(NOT actual_hash STREQUAL expected_hash)
      message(
        FATAL_ERROR "${shell} ${run} differs from ${golden} byte for byte")
    endif()
  endforeach()
  shell_run(
    "${shell} file"
    0
    ${args}
    --name
    myapp
    --out
    "${script}")
  file(SHA256 "${script}" actual_hash)
  if(NOT actual_hash STREQUAL expected_hash)
    message(FATAL_ERROR "${script} differs from ${golden} byte for byte")
  endif()
  shell_run(
    "${shell} invalid name"
    2
    ${args}
    --name
    "a b")
  if(NOT shell_err MATCHES "configforge gen --schema")
    message(FATAL_ERROR "${shell} missing usage on invalid name\n${shell_err}")
  endif()
endforeach()

find_program(BASH bash)
find_program(ZSH zsh)
find_program(FISH fish)
find_program(PWSH pwsh)
shell_syntax(BASH -n ./myapp.bash)
shell_syntax(ZSH -n ./myapp.zsh)
shell_syntax(FISH --no-execute ./myapp.fish)
string(REPLACE "'" "''" pwsh_script "${WORK}/myapp.powershell")
shell_syntax(
  PWSH -NoProfile -Command
  "[scriptblock]::Create([IO.File]::ReadAllText('${pwsh_script}')) | Out-Null")

if(BASH)
  shell_run(
    "bash enum"
    0
    "${BASH}"
    -c
    [=[source ./myapp.bash
COMP_WORDS=(myapp --log.level "")
COMP_CWORD=2
_myapp_complete
echo "${COMPREPLY[*]}"]=])
  if(NOT shell_out STREQUAL "debug info warn\n")
    message(FATAL_ERROR "bash enum: ${shell_out}")
  endif()
  shell_run(
    "bash flags"
    0
    "${BASH}"
    -c
    [=[source ./myapp.bash
COMP_WORDS=(myapp --p)
COMP_CWORD=1
_myapp_complete
echo "${COMPREPLY[*]}"]=])
  if(NOT shell_out STREQUAL "--password --port\n")
    message(FATAL_ERROR "bash flags: ${shell_out}")
  endif()
endif()

# A program with commands (D-296): what is offered depends on the words before.
foreach(shell bash zsh fish powershell)
  shell_run(
    "${shell} commands"
    0
    "${GEN}"
    --schema
    "${CMAKE_CURRENT_LIST_DIR}/commands.schema.json"
    --lang
    "${shell}"
    --name
    tool
    --out
    "${WORK}/tool.${shell}")
endforeach()

function(shell_offers name want)
  if(NOT shell_out STREQUAL "${want}")
    message(FATAL_ERROR "${name}:\n${shell_out}expected:\n${want}")
  endif()
endfunction()

if(BASH)
  file(
    WRITE "${WORK}/ask.bash"
    [=[source ./tool.bash
ask() {
    COMP_WORDS=("$@")
    COMP_CWORD=$(($# - 1))
    _tool_complete
    echo "${COMPREPLY[*]}"
}
ask tool ""
ask tool serve --
ask tool -v serve --level ""
ask tool remote ""
ask tool remote add --n
]=])
  shell_run("bash commands" 0 "${BASH}" ./ask.bash)
  shell_offers(
    "bash commands"
    "--verbose serve build remote
--verbose --port --level --root
debug info
--verbose add list
--name
")
endif()

# _arguments itself is Zsh's: what it is given is looked at.
if(ZSH)
  file(
    WRITE "${WORK}/ask.zsh"
    [=[_arguments() { print -r -- "$CURRENT ${(j:,:)words} ${#@} $@[-1]" }
ask() {
    local -a words
    local CURRENT
    words=("$@")
    CURRENT=$#
    source ./tool.zsh
}
ask tool ""
ask tool -v serve --level=
ask tool remote ""
ask tool remote add x --n
]=])
  shell_run("zsh commands" 0 "${ZSH}" -f ./ask.zsh)
  shell_offers(
    "zsh commands"
    "2 tool, 2 1:command:(serve build remote)
3 tool,-v,--level= 5 *:file:_files
2 tool, 2 1:command:(add list)
3 tool,x,--n 3 *:file:_files
")
endif()

if(FISH)
  file(
    WRITE "${WORK}/ask.fish"
    [=[source ./tool.fish
for line in "tool serve --" "tool serve --level " "tool remote " "tool remote add --n"
    string join -- " " (complete -C $line | string replace -r "\t.*" "" | sort)
end
true # string join of one word is 1
]=])
  shell_run("fish commands" 0 "${FISH}" --no-config ./ask.fish)
  shell_offers(
    "fish commands"
    "--level --port --root --verbose
debug info
add list
--name
")
endif()

foreach(shell bash zsh fish powershell)
  file(REMOVE "${WORK}/myapp.${shell}" "${WORK}/tool.${shell}"
       "${WORK}/ask.${shell}")
endforeach()

# What a command is for stands beside it, and a hidden key nowhere (D-303).
foreach(shell bash zsh fish powershell)
  shell_run(
    "${shell} told"
    0
    "${GEN}"
    --schema
    "${CMAKE_CURRENT_LIST_DIR}/told.schema.json"
    --lang
    "${shell}"
    --name
    tool
    --out
    "${WORK}/told.${shell}")
  file(READ "${WORK}/told.${shell}" told)
  if(told MATCHES "dump|raw")
    message(FATAL_ERROR "${shell}: a hidden key: ${told}")
  endif()
endforeach()
if(NOT told MATCHES "'serve', 'Answers ''requests'': 1:2 .\\$x.'")
  message(FATAL_ERROR "powershell told: ${told}")
endif()
# _arguments reads the words between "((" and "))" with eval.
if(ZSH)
  file(
    WRITE "${WORK}/told_ask.zsh"
    [=[_arguments() {
    local last="$@[-1]"
    local -a words
    last="${last#1:command:\(\(}"
    eval "words=( ${last%\)\)} )"
    print -rl -- $words
}
words=(tool "")
CURRENT=2
source ./told.zsh
]=])
  shell_run("zsh told" 0 "${ZSH}" -f ./told_ask.zsh)
  shell_offers("zsh told" "serve:Answers 'requests': 1:2 [$x]\nremote\n")
endif()
if(FISH)
  file(WRITE "${WORK}/told_ask.fish" "source ./told.fish\ncomplete -C 'tool s'\n")
  shell_run("fish told" 0 "${FISH}" --no-config ./told_ask.fish)
  shell_offers("fish told" "serve\tAnswers 'requests': 1:2 [$x]\n")
endif()
foreach(shell bash zsh fish powershell)
  file(REMOVE "${WORK}/told.${shell}" "${WORK}/told_ask.${shell}")
endforeach()
