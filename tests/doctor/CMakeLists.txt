add_executable(doctor_fixtures fixtures.c)
target_link_libraries(doctor_fixtures PRIVATE configforge)
set_target_properties(
  doctor_fixtures
  PROPERTIES C_STANDARD 90
             C_STANDARD_REQUIRED ON
             C_EXTENSIONS OFF)
configforge_apply_warnings(doctor_fixtures)
# Without this the target links a sanitised library without the
# sanitiser runtime, which fails at link time rather than at run time -
# confusingly, because the message names the library and not the
# target that forgot.
configforge_apply_analysis(doctor_fixtures)

# The fixtures are generated first; every later test depends on them
# through a fixture dependency so the order is a statement rather than
# a hope about how ctest happens to schedule.
add_test(NAME doctor.fixtures COMMAND doctor_fixtures)
set_tests_properties(doctor.fixtures PROPERTIES FIXTURES_SETUP DOCTOR_REPORTS)
if(NOT TARGET doctor)
  return() # the fixtures alone, for gen
endif()

# Register one Doctor invocation as a test.
#
# ~~~
# doctor_case(<name> <expected-exit-code> <arg>...)
# ~~~
function(doctor_case name expect_fail)
  add_test(
    NAME doctor.${name}
    COMMAND
      ${CMAKE_COMMAND} -DDOCTOR=$<TARGET_FILE:doctor> -DARGS=${ARGN}
      -DEXPECT_FAIL=${expect_fail} -P
      ${CMAKE_SOURCE_DIR}/tests/doctor/run.cmake)
  set_tests_properties(doctor.${name} PROPERTIES FIXTURES_REQUIRED
                                                 DOCTOR_REPORTS)
endfunction()

# A clean report exits 0, and one with a finding at the --fail-on level 1.
# The exit code is the interface a CI job uses, so it is what gets
# asserted.
doctor_case(lint_clean 0 lint|cf_fx_staging.json)
# A dead source is a warning by default: a system file wholly overridden
# by a user's is often intended. It fails a run that asks for warnings.
doctor_case(lint_dead 0 lint|cf_fx_dead.json)
doctor_case(lint_dead_strict 1 lint|cf_fx_dead.json|--fail-on|warning)
doctor_case(dump 0 dump|cf_fx_prod.json)
doctor_case(explain 0 explain|cf_fx_prod.json|server.port)
# A document says what it was read as and how it was chosen (D-73); a
# report from a configuration with none says nothing of the kind.
doctor_case(explain_document 0 explain|cf_fx_doc.json|server.port)
doctor_case(explain_missing 2 explain|cf_fx_prod.json|no.such.key)
doctor_case(diff 0 diff|cf_fx_prod.json|cf_fx_staging.json)
doctor_case(lint_policy 1 lint|cf_fx_leak.json)
doctor_case(lint_rules 0 lint|cf_fx_rules.json)
doctor_case(lint_twice 1 lint|cf_fx_twice.json)
doctor_case(lint_sources 1 lint|cf_fx_sources.json)
# A key nothing won is still a key: the secret it refused is found, and
# explain shows the candidate that was refused.
doctor_case(lint_unset 1 lint|cf_fx_unset.json)
doctor_case(explain_unset 0 explain|cf_fx_unset.json|license.code)
doctor_case(lint_files_secret 0 lint|cf_fx_files.json|--fail-on|never)
doctor_case(not_a_report 2 dump|cf_fx_staging.ini)
# A sequence, oldest first: what changed from each report to the next,
# and since which report a key has been what it is. A change is info, so
# it fails only a run that asks for info; a report that cannot be read,
# or a key none of them has, is unusable input.
doctor_case(history 0 history|cf_fx_prod.json|cf_fx_staging.json)
doctor_case(history_strict 1
            history|cf_fx_prod.json|cf_fx_staging.json|--fail-on|info)
doctor_case(history_unreadable 2 history|cf_fx_prod.json|cf_fx_none.json)
doctor_case(blame 0 blame|server.port|cf_fx_prod.json|cf_fx_staging.json)
doctor_case(blame_missing 2 blame|no.such.key|cf_fx_prod.json)
# A set of reports, one a host: the keys they do not all agree on. A drift is
# a warning and this command fails on a warning, so a set that differs is 1.
doctor_case(drift_pair 1 drift|cf_fx_prod.json|cf_fx_staging.json)
doctor_case(drift_pair_never 0
            drift|cf_fx_prod.json|cf_fx_staging.json|--fail-on|never)
doctor_case(drift_pair_unreadable 2 drift|cf_fx_prod.json|cf_fx_none.json)
# Only what a change touched: nothing, against itself, so the info that a
# plain lint shows fails no run; a source the change went through keeps
# its warning; and the flag without a base is unusable.
set(only --only-changed)
doctor_case(
  only_changed_none 0
  lint|cf_fx_staging.json|--base|cf_fx_staging.json|${only}|--fail-on|info)
doctor_case(
  only_changed_source 1
  lint|cf_fx_dead.json|--base|cf_fx_prod.json|${only}|--fail-on|warning)
doctor_case(only_changed_alone 2 lint|cf_fx_staging.json|--only-changed)
doctor_case(base_alone 2 lint|cf_fx_staging.json|--base|cf_fx_prod.json)

# `check`, `gen` and `formats` went to configforge-gen and configforge-codec
# in 1.7.0 (tests/gen, tests/codec); here they are a command Doctor does not
# know, as any other.
set(contract ${CMAKE_CURRENT_SOURCE_DIR}/contract.schema.json)
doctor_case(moved_check 2 check|--schema|${contract}|cf_fx_contract_ok.json)

# The GitHub Action's scripts and the pre-commit hook (actions/doctor),
# as a project's CI runs them. Bash on a Unix host only: on Windows the
# bash on PATH may be WSL's, which would not see this build's paths.
if(CMAKE_HOST_UNIX)
  find_program(CF_BASH bash)
  find_program(CF_GIT git)
  if(CF_BASH AND TARGET configforge_gen)
    set(cf_action_git)
    if(CF_GIT)
      set(cf_action_git -DDIFF=$<TARGET_FILE:configforge_diff> -DGIT=${CF_GIT})
    endif()
    add_test(
      NAME doctor.action
      COMMAND
        ${CMAKE_COMMAND} -DDOCTOR=$<TARGET_FILE:doctor>
        -DGEN=$<TARGET_FILE:configforge_gen> -DBASH=${CF_BASH} ${cf_action_git}
        -DACTION=${CMAKE_SOURCE_DIR}/actions/doctor
        -DWORK=${CMAKE_CURRENT_BINARY_DIR} -P
        ${CMAKE_CURRENT_SOURCE_DIR}/action.cmake)
    set_tests_properties(doctor.action PROPERTIES FIXTURES_REQUIRED
                                                  DOCTOR_REPORTS)
  endif()
endif()

# Doctor from Python (bindings/python): the same findings, read from the
# program's SARIF output. Where there is a Python 3 to run it.
find_package(
  Python3
  COMPONENTS Interpreter
  QUIET)
if(Python3_Interpreter_FOUND AND CF_WITH_SCHEMA)
  add_test(
    NAME doctor.python
    COMMAND
      ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/doctor/test_python.py
      ${CMAKE_SOURCE_DIR}/bindings/python/src $<TARGET_FILE:doctor>
      ${CMAKE_CURRENT_BINARY_DIR})
  set_tests_properties(doctor.python PROPERTIES FIXTURES_REQUIRED
                                                DOCTOR_REPORTS)
endif()

# The version Doctor reports is the one cf_version.h says, with the
# commit after it when the build knew one.
add_test(NAME doctor.version COMMAND doctor --version)
set_tests_properties(
  doctor.version
  PROPERTIES
    PASS_REGULAR_EXPRESSION
    "^ConfigForge Doctor ${PROJECT_VERSION}( \\([0-9a-f]+(-dirty)?\\))?\n$")

# A baseline turns a failing run into a passing one and reports what no
# longer matches. Written by the test rather than checked in, so it
# cannot drift away from the fixture it refers to.
add_test(NAME doctor.baseline
         COMMAND ${CMAKE_COMMAND} -DDOCTOR=$<TARGET_FILE:doctor> -P
                 ${CMAKE_SOURCE_DIR}/tests/doctor/baseline.cmake)
set_tests_properties(doctor.baseline PROPERTIES FIXTURES_REQUIRED
                                                DOCTOR_REPORTS)

# The git config adapter, the first of the foreign ones. It writes its
# own input, so it needs no fixture.
add_test(NAME doctor.git
         COMMAND ${CMAKE_COMMAND} -DDOCTOR=$<TARGET_FILE:doctor> -P
                 ${CMAKE_SOURCE_DIR}/tests/doctor/git.cmake)

# Spring Boot's /actuator/env, .NET's GetDebugView() and systemd's
# cat-config, the same way.
foreach(adapter spring dotnet systemd)
  add_test(NAME doctor.${adapter}
           COMMAND ${CMAKE_COMMAND} -DDOCTOR=$<TARGET_FILE:doctor> -P
                   ${CMAKE_SOURCE_DIR}/tests/doctor/${adapter}.cmake)
endforeach()

# Severity a project chose, severity a profile implies, and SARIF.
add_test(NAME doctor.severity
         COMMAND ${CMAKE_COMMAND} -DDOCTOR=$<TARGET_FILE:doctor> -P
                 ${CMAKE_SOURCE_DIR}/tests/doctor/severity.cmake)
set_tests_properties(doctor.severity PROPERTIES FIXTURES_REQUIRED
                                                DOCTOR_REPORTS)

if(CF_WITH_TOML AND TARGET configforge_gen)
  add_test(
    NAME doctor.predicted
    COMMAND
      ${CMAKE_COMMAND} -DDOCTOR=$<TARGET_FILE:doctor>
      -DGEN=$<TARGET_FILE:configforge_gen>
      -DWORK=${CMAKE_CURRENT_BINARY_DIR}/predicted -P
      ${CMAKE_CURRENT_SOURCE_DIR}/predicted.cmake)
  set_tests_properties(doctor.predicted PROPERTIES FIXTURES_REQUIRED
                                                   DOCTOR_REPORTS)
endif()

# The jq filters of docs/Doctor.md that draw a report's references,
# renames and sources; skipped where jq is not installed.
add_test(
  NAME doctor.graph_jq
  COMMAND
    ${CMAKE_COMMAND} -DSOURCE_DIR=${CMAKE_SOURCE_DIR}
    -DWORK=${CMAKE_CURRENT_BINARY_DIR} -P
    ${CMAKE_SOURCE_DIR}/tests/doctor/graph_jq.cmake)
set_tests_properties(
  doctor.graph_jq PROPERTIES FIXTURES_REQUIRED DOCTOR_REPORTS
                             SKIP_REGULAR_EXPRESSION "skipped: jq")

# No secret in any output, from a full report as from a blind one; and
# text from a report kept from becoming a workflow command in a CI log,
# or a mention or a link in a pull-request comment. "marker" is the gate:
# a marker secret in every state, through every command and format.
foreach(
  script
  secrets
  marker
  refusals
  escape
  redact
  keyed
  drift
  misread
  unread
  contract)
  if(script STREQUAL "contract" AND NOT (CF_WITH_SCHEMA AND CF_WITH_MEMBERS))
    continue()
  endif()
  add_test(NAME doctor.${script}
           COMMAND ${CMAKE_COMMAND} -DDOCTOR=$<TARGET_FILE:doctor> -P
                   ${CMAKE_SOURCE_DIR}/tests/doctor/${script}.cmake)
  set_tests_properties(doctor.${script} PROPERTIES FIXTURES_REQUIRED
                                                   DOCTOR_REPORTS)
endforeach()

# Doctor as a library (cf_doctor.h): a program linting itself, in
# process, with no report on disk.
add_executable(doctor_api test_api.c)
target_link_libraries(doctor_api PRIVATE configforge_doctor)
set_target_properties(
  doctor_api
  PROPERTIES C_STANDARD 90
             C_STANDARD_REQUIRED ON
             C_EXTENSIONS OFF)
configforge_apply_warnings(doctor_api)
configforge_apply_analysis(doctor_api)
add_test(NAME doctor.api COMMAND doctor_api)
# The one case whose value is its volume (a complexity bound: sixteen
# times the keys), a test of its own so that the rest stays cheap under a
# slow checker and the msan shards can balance it.
add_test(NAME doctor.api.scales COMMAND doctor_api scales)
set_tests_properties(doctor.api.scales PROPERTIES LABELS slow)

# doctor.pull and doctor.pull.tcp on Windows too: AF_UNIX (C-10c-m) and
# Winsock TCP (C-10d-m).
if(UNIX OR WIN32)
  add_executable(doctor_pull_test test_pull.c)
  target_link_libraries(doctor_pull_test PRIVATE configforge_doctor)
  set_target_properties(
    doctor_pull_test
    PROPERTIES C_STANDARD 90
               C_STANDARD_REQUIRED ON
               C_EXTENSIONS OFF)
  configforge_apply_warnings(doctor_pull_test)
  configforge_apply_analysis(doctor_pull_test)
  add_test(NAME doctor.pull COMMAND doctor_pull_test $<TARGET_FILE:doctor>)
  set_tests_properties(doctor.pull PROPERTIES TIMEOUT 90)
  # Each transport fixture owns its captures, including under parallel CTest.
  file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/pull-tcp")
  add_test(
    NAME doctor.pull.tcp
    COMMAND doctor_pull_test $<TARGET_FILE:doctor> tcp
    WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/pull-tcp")
  set_tests_properties(doctor.pull.tcp PROPERTIES TIMEOUT 90)
endif()
