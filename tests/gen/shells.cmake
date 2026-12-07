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

foreach(shell bash zsh fish powershell)
  file(REMOVE "${WORK}/myapp.${shell}")
endforeach()
