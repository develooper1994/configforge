# Y-34 (D-214): `gen check --report`, a predicted report from files and a
# contract. Run with -DGEN=<configforge-gen> -DWORK=<a directory of its own>.
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
set(DIR "${CMAKE_CURRENT_LIST_DIR}")
set(SCHEMA "${DIR}/app.schema.json")

# gen_run(<name> <expected-exit> <arg>...): sets gen_out and gen_err.
function(gen_run name expected)
  execute_process(
    COMMAND "${GEN}" check ${ARGN}
    WORKING_DIRECTORY "${DIR}"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
  if(NOT "${rc}" STREQUAL "${expected}")
    message(
      FATAL_ERROR "${name}: expected exit ${expected}, got ${rc}\n${out}${err}")
  endif()
  set(gen_out "${out}" PARENT_SCOPE)
  set(gen_err "${err}" PARENT_SCOPE)
endfunction()

function(expect name text pattern)
  if(NOT "${text}" MATCHES "${pattern}")
    message(FATAL_ERROR "${name}: no match for ${pattern} in\n${text}")
  endif()
endfunction()

function(expect_not name text pattern)
  if("${text}" MATCHES "${pattern}")
    message(FATAL_ERROR "${name}: unexpected ${pattern} in\n${text}")
  endif()
endfunction()

# (a) without --report, as before.
gen_run(a 0 --schema "${SCHEMA}" good.toml)
expect(a "${gen_out}" "ok: 1 file\\(s\\)")
gen_run(a_bad 1 --schema "${SCHEMA}" bad.toml)

# (b) a predicted report, exit 0 whatever the findings.
set(R "${WORK}/r.json")
gen_run(b 0 --schema "${SCHEMA}" --report "${R}" --unknown warn bad.toml)
file(READ "${R}" report)
expect(b_mark "${report}" "\"predicted\": true")
expect(b_application "${report}" "\"application\": [{] \"name\": \"checkapp\"")
expect(b_unknown "${report}" "\"server.prot\"")
expect(b_place "${report}" "bad.toml:1")
# (c) a refused candidate for server.port, from line 2.
expect(c "${report}" "bad.toml:2")
expect(c_refused "${report}" "rejected")
# (i) Keep the refusal and its place, but neither the rejected value nor raw reason.
expect(b_refusal_kind "${report}" "\"reason\": \"out of range\", \"reason_kind\": \"range\"")
expect_not(b_refused_value "${report}" "70000")

# (h) the same inputs, the same bytes.
set(R2 "${WORK}/r2.json")
gen_run(h 0 --schema "${SCHEMA}" --report "${R2}" --unknown warn bad.toml)
execute_process(COMMAND ${CMAKE_COMMAND} -E compare_files "${R}" "${R2}"
                RESULT_VARIABLE same)
if(NOT same EQUAL 0)
  message(FATAL_ERROR "h: two reports of the same files differ")
endif()

# (d) --report - writes the report to stdout.
gen_run(d 0 --schema "${SCHEMA}" --report - --unknown warn bad.toml)
expect(d "${gen_out}" "\"predicted\": true")

# (g) a duplicate key in YAML shows both places.
gen_run(g 0 --schema "${SCHEMA}" --report - --unknown warn bad.yaml)
expect(g1 "${gen_out}" "bad.yaml:3")
expect(g2 "${gen_out}" "bad.yaml:4")

# (e) a file that cannot be read: exit 2, no report.
set(R3 "${WORK}/r3.json")
gen_run(e 2 --schema "${SCHEMA}" --report "${R3}" --unknown warn none.toml)
if(EXISTS "${R3}")
  message(FATAL_ERROR "e: a report was written for a file that is not there")
endif()

# (f) an option twice, or without a path, is the usage.
gen_run(f 2 --schema "${SCHEMA}" --report "${R3}" --report "${R3}" good.toml)
gen_run(f_path 2 --schema "${SCHEMA}" good.toml --report)
# Option values must not be registered as files when options follow inputs.
gen_run(interleaved 0 good.toml --schema "${SCHEMA}" --unknown warn --report -)
gen_run(f_unknown 2 --schema "${SCHEMA}" --unknown maybe good.toml)

# A report of good.toml names no finding but is still marked.
gen_run(ok 0 --schema "${SCHEMA}" --report - good.toml)
expect(ok "${gen_out}" "\"predicted\": true")
expect_not(ok_secret "${gen_out}" "hunter2")
expect(ok_sensitive "${gen_out}" "\"sensitive\": true")

# Non-text root titles and nested titles are not the application's name.
file(READ "${SCHEMA}" schema_text)
string(REPLACE "\"title\": \"checkapp\","
               "\"title\": 42, \"description\": \"checkapp\","
               schema_text "${schema_text}")
string(REPLACE "\"port\": {\"type\"" "\"port\": {\"title\": \"nested\", \"type\""
               schema_text "${schema_text}")
file(WRITE "${WORK}/untitled.json" "${schema_text}")
gen_run(untitled 0 --schema "${WORK}/untitled.json" --report - good.toml)
expect(untitled "${gen_out}" "\"application\": [{] \"name\": null")

# Readable invalid values are refusals in a report, not an input error.
file(WRITE "${WORK}/range.toml" "server.port = 70000\n")
file(WRITE "${WORK}/lower.toml" "server.port = 8080\n")
gen_run(range_strict 1 --schema "${SCHEMA}" "${WORK}/range.toml")
gen_run(range_default 0 --schema "${SCHEMA}" --report - "${WORK}/range.toml")
set(range_default "${gen_out}")
gen_run(range_reject 0 --schema "${SCHEMA}" --report - --unknown reject
        "${WORK}/range.toml")
if(NOT gen_out STREQUAL range_default)
  message(FATAL_ERROR "report with implicit and explicit reject should match")
endif()
expect(range_refused "${gen_out}"
       "range.toml:1:[0-9]+\", \"outcome\": \"rejected\"")
expect(range_no_value "${gen_out}" "\"selected\": null")
expect_not(range_refused_value "${gen_out}" "70000")
gen_run(range_fallback 0 --schema "${SCHEMA}" --report - --unknown reject
        "${WORK}/lower.toml" "${WORK}/range.toml")
expect(fallback_refused "${gen_out}"
       "range.toml:1:[0-9]+\", \"outcome\": \"rejected\"")
expect(fallback_winner "${gen_out}"
       "\"selected\": [{] \"source\": \"[^\"]*lower.toml\"")
expect(fallback_usable_value "${gen_out}" "\"value\": 8080")

# Reject keeps the unknown candidate without selecting it; warn stays eligible.
file(WRITE "${WORK}/unknown.toml" "server.prot = 1\n")
gen_run(unknown_strict 1 --schema "${SCHEMA}" "${WORK}/unknown.toml")
gen_run(unknown_reject 0 --schema "${SCHEMA}" --report - --unknown reject
        "${WORK}/unknown.toml")
expect(unknown_refused "${gen_out}"
       "unknown.toml:1:[0-9]+\", \"outcome\": \"rejected\"")
expect(unknown_no_value "${gen_out}" "\"selected\": null")
gen_run(unknown_warn 0 --schema "${SCHEMA}" --report - --unknown warn
        "${WORK}/unknown.toml")
expect(unknown_warn_winner "${gen_out}"
       "\"selected\": [{] \"source\": \"[^\"]*unknown.toml\"")

# Required-but-absent keys have neither a synthetic candidate nor a winner.
file(READ "${SCHEMA}" required_schema)
string(REPLACE "\"server\": {" "\"server\": { \"required\": [\"port\"],"
               required_schema "${required_schema}")
file(WRITE "${WORK}/required.json" "${required_schema}")
file(WRITE "${WORK}/missing.toml" "log.level = \"info\"\n")
gen_run(required_strict 1 --schema "${WORK}/required.json" "${WORK}/missing.toml")
foreach(mode reject warn)
  gen_run(required_${mode} 0 --schema "${WORK}/required.json" --report - --unknown
          "${mode}" "${WORK}/missing.toml")
  string(REPLACE "\r" "" required_report "${gen_out}")
  set(definition "\"definition\": [{] \"type\": \"int\", \"required\": true[^\n]*")
  set(no_value "\"candidates\": [[]\n +[]],\n +\"selected\": null")
  expect(required_no_value "${required_report}"
         "\"server.port\": [{]\n +${definition}\n +${no_value}")
endforeach()

# A short stdout report can fit in stdio's buffer before the first write.
# On Linux use a real failing sink, only when it is a writable device.
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux" AND EXISTS "/dev/full")
  find_program(DEVICE_TEST test)
  if(DEVICE_TEST)
    execute_process(COMMAND "${DEVICE_TEST}" -c /dev/full
                    RESULT_VARIABLE sink_device)
    execute_process(COMMAND "${DEVICE_TEST}" -w /dev/full
                    RESULT_VARIABLE sink_writable)
    if(sink_device EQUAL 0 AND sink_writable EQUAL 0)
      set(stdout_schema "${WORK}/stdout.schema.json")
      set(stdout_config "${WORK}/stdout.toml")
      file(WRITE "${stdout_schema}"
           "{\"type\":\"object\",\"properties\":{\"port\":{\"type\":\"integer\"}}}\n")
      file(WRITE "${stdout_config}" "port = 42\n")
      gen_run(stdout_control 0 --schema "${stdout_schema}" --report - "${stdout_config}")
      expect(stdout_control "${gen_out}" "\"predicted\": true")
      execute_process(
        COMMAND "${GEN}" check --schema "${stdout_schema}" --report - "${stdout_config}"
        OUTPUT_FILE "/dev/full"
        RESULT_VARIABLE stdout_rc
        ERROR_VARIABLE stdout_err)
      if(NOT "${stdout_rc}" STREQUAL "2")
        message(FATAL_ERROR "stdout write failure: expected exit 2, got ${stdout_rc}")
      endif()
      expect(stdout_error "${stdout_err}" "gen: cannot write the report to standard output")
    endif()
  endif()
endif()

# A decoded reference with no value keeps its authored place in a report.
set(ref_schema "${WORK}/ref.schema.json")
set(ref_ok "${WORK}/ref-ok.toml")
set(ref_upper "${WORK}/ref-upper.toml")
set(ref_lower "${WORK}/ref-lower.toml")
file(WRITE "${ref_schema}" [=[{"type":"object","properties":{
  "alias":{"type":"string"}, "consumer":{"type":"string"},
  "origin":{"type":"string"}, "unset":{"type":"string"}}}
]=])
file(WRITE "${ref_ok}" [=[origin = "upstream"
alias = "${origin}"
consumer = "${alias}"
]=])
file(WRITE "${ref_upper}" [=[alias = "${unset}"
consumer = "${alias}"
]=])
file(WRITE "${ref_lower}" "alias = \"lower value\"\n")

function(expect_ref name report key pattern)
  string(REPLACE "\r" "" report "${report}")
  string(REGEX MATCH "\n    \"${key}\": [{](\n      [^\n]*)*\n    [}]" entry "${report}")
  expect("${name}" "${entry}" "${pattern}")
endfunction()

gen_run(ref_valid 0 --schema "${ref_schema}" --report - "${ref_ok}")
expect_ref(ref_valid_alias "${gen_out}" alias "\"value\": \"upstream\"")
expect_ref(ref_valid_consumer "${gen_out}" consumer "\"value\": \"upstream\"")
gen_run(ref_strict 1 --schema "${ref_schema}" "${ref_upper}")
gen_run(ref_strict_fallback 1 --schema "${ref_schema}" "${ref_lower}" "${ref_upper}")
gen_run(ref_missing 0 --schema "${ref_schema}" --report - "${ref_upper}")
foreach(key alias consumer)
  expect_ref("ref_${key}_reason" "${gen_out}" "${key}" "\"reason_kind\": \"no-value\"")
  expect_ref("ref_${key}_not_selected" "${gen_out}" "${key}" "\"selected\": null")
endforeach()
expect_ref(ref_alias_place "${gen_out}" alias
           "ref-upper.toml:1:[0-9]+\", \"outcome\": \"rejected\"")
expect_ref(ref_consumer_place "${gen_out}" consumer
           "ref-upper.toml:2:[0-9]+\", \"outcome\": \"rejected\"")
gen_run(ref_fallback 0 --schema "${ref_schema}" --report - "${ref_lower}" "${ref_upper}")
expect_ref(ref_fallback_rejected "${gen_out}" alias "\"reason_kind\": \"no-value\"")
expect_ref(ref_fallback_winner "${gen_out}" alias
           "\"selected\": [{] \"source\": \"[^\"]*ref-lower.toml\"")
expect_ref(ref_fallback_consumer "${gen_out}" consumer "\"value\": \"lower value\"")

# Unresolved structural problems still fail rather than writing a partial report.
set(structural_report "${WORK}/structural.json")
file(WRITE "${WORK}/ref-cycle.toml" [=[alias = "${consumer}"
consumer = "${alias}"
]=])
gen_run(ref_cycle 2 --schema "${ref_schema}" --report "${structural_report}"
        "${WORK}/ref-cycle.toml")
expect(ref_cycle_diagnostic "${gen_err}" "references lead back to it")
file(WRITE "${WORK}/list.schema.json" [=[{"type":"object","properties":{
  "items":{"type":"array","items":{"type":"string"}}}}
]=])
file(WRITE "${WORK}/list.toml" [=[[items]
count = 2
0 = "one"
]=])
gen_run(list_shape 2 --schema "${WORK}/list.schema.json" --report "${structural_report}"
        "${WORK}/list.toml")
expect(list_shape_diagnostic "${gen_err}" "list count 2 has only 1 selected elements")
if(EXISTS "${structural_report}")
  message(FATAL_ERROR "a structural failure wrote an incomplete report")
endif()

# Two files set one key: the later file wins, and the report names that
# file as the source of its candidate, not the first file it was given.
# Each argument has a rank of its own, as cf_builder_app_files does it
# (docs/plan/C-change-2.md: two sources at one rank are named alike).
file(WRITE "${WORK}/first.toml" "[server]\nport = 8081\n")
file(WRITE "${WORK}/second.toml" "[server]\nport = 8082\n")
gen_run(origin 0 --schema "${SCHEMA}" --report - "${WORK}/first.toml" "${WORK}/second.toml")
expect_ref(origin_value "${gen_out}" server.port "\"value\": 8082")
expect_ref(origin_selected "${gen_out}" server.port
           "\"selected\": [{] \"source\": \"[^\"]*second.toml\"")
expect_ref(origin_at "${gen_out}" server.port "\"source\": \"[^\"]*second.toml\"[^\n]*second.toml:2")
expect_ref(origin_overridden "${gen_out}" server.port
           "\"source\": \"[^\"]*first.toml\"[^\n]*first.toml:2")
gen_run(origin_swapped 0 --schema "${SCHEMA}" --report - "${WORK}/second.toml" "${WORK}/first.toml")
expect_ref(origin_swapped_value "${gen_out}" server.port "\"value\": 8081")
expect_ref(origin_swapped_selected "${gen_out}" server.port
           "\"selected\": [{] \"source\": \"[^\"]*first.toml\"")
# Sixteen files, the most the builder takes: the last still wins and is
# named; a seventeenth is unusable input.
set(many "")
foreach(k RANGE 1 17)
  file(WRITE "${WORK}/many${k}.toml" "[server]\nport = 80${k}\n")
  if(k LESS 17)
    list(APPEND many "${WORK}/many${k}.toml")
  endif()
endforeach()
gen_run(origin_sixteen 0 --schema "${SCHEMA}" --report - ${many})
expect_ref(origin_sixteen_value "${gen_out}" server.port "\"value\": 8016")
expect_ref(origin_sixteen_selected "${gen_out}" server.port
           "\"selected\": [{] \"source\": \"[^\"]*many16.toml\"")
gen_run(origin_seventeen 2 --schema "${SCHEMA}" ${many} "${WORK}/many17.toml")
expect(origin_seventeen_why "${gen_err}" "^gen: more than 16 sources")

# A refused value is named with its place, as a file's own refusal is.
gen_run(placed 1 --schema "${SCHEMA}" --unknown warn bad.toml)
expect(placed_why "${gen_out}" "bad.toml:3:13: log.level: ")

# A file that cannot be read is unusable input, not a finding.
gen_run(no_file 2 --schema "${SCHEMA}" good.toml "${WORK}/none.toml")
expect(no_file_why "${gen_err}" "^gen: cannot open ")
gen_run(a_directory 2 --schema "${SCHEMA}" "${WORK}")
gen_run(dash 2 --schema "${SCHEMA}" -)

file(REMOVE_RECURSE "${WORK}")
