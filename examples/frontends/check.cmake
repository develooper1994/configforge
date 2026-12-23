# One front end of the Guide's "A language in front of ConfigForge": its
# export goes into `gen build`, and the TOML that comes out is golden.toml
# for every one of them. Run by tests/CMakeLists.txt with TOOL, GEN and
# WORK defined. A tool that is not on the PATH is reported as skipped.

set(here "${CMAKE_CURRENT_LIST_DIR}")

if(TOOL STREQUAL "cue")
  set(args export "${here}/app.cue")
elseif(TOOL STREQUAL "pkl")
  set(args eval -f json "${here}/app.pkl")
elseif(TOOL STREQUAL "jsonnet")
  set(args "${here}/app.jsonnet")
elseif(TOOL STREQUAL "dhall-to-json")
  set(args --file "${here}/app.dhall")
elseif(TOOL STREQUAL "nickel")
  set(args export "${here}/app.ncl")
elseif(TOOL STREQUAL "kcl")
  set(args run "${here}/app.k" --format json)
else()
  message(FATAL_ERROR "no front end called '${TOOL}'")
endif()

find_program(exe NAMES ${TOOL})
if(NOT exe)
  message("skipped: ${TOOL} not found")
  return()
endif()

# A directory of its own: some of these tools write beside where they run.
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")

set(json "fe_${TOOL}.json")
execute_process(
  COMMAND "${exe}" ${args}
  WORKING_DIRECTORY "${WORK}"
  OUTPUT_FILE "${WORK}/${json}"
  ERROR_VARIABLE err
  RESULT_VARIABLE rc)
if(NOT rc STREQUAL "0")
  message(FATAL_ERROR "${TOOL}: the export failed (${rc}):\n${err}")
endif()

execute_process(
  COMMAND "${GEN}" build --schema "${here}/app.schema.json" --source
          "${json}=user-file" --target toml --out out.toml
  WORKING_DIRECTORY "${WORK}"
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
  RESULT_VARIABLE rc)
if(NOT rc STREQUAL "0")
  message(FATAL_ERROR "gen build failed (${rc}):\n${out}${err}")
endif()

execute_process(
  COMMAND "${CMAKE_COMMAND}" -E compare_files --ignore-eol "${WORK}/out.toml"
          "${here}/golden.toml" RESULT_VARIABLE rc)
if(NOT rc STREQUAL "0")
  file(READ "${WORK}/out.toml" got)
  message(FATAL_ERROR "${TOOL}: not golden.toml:\n${got}")
endif()
