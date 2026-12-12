# Y-40-m (D-219): `gen hover`, the contract's schema with a report's
# origins in each key's hover text. Run with -DGEN=<configforge-gen>
# -DWORK=<a directory of its own>. r.json and refused.json are reports
# `gen check --report` wrote of site.toml and base.toml; app.hover.json
# is what `gen hover` writes of r.json; schema.golden.json is what
# `gen schema --from tests/gen_check/good.toml --title checkapp` wrote
# before the writer gained its hover member.
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
set(DIR "${CMAKE_CURRENT_LIST_DIR}")

# gen_run(<name> <expected-exit> <arg>...): sets gen_out and gen_err.
function(gen_run name expected)
  execute_process(
    COMMAND "${GEN}" ${ARGN}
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

# same(<name> <a> <b> [<option>]): the option is --ignore-eol for a file
# written in text mode, which has CRLF line ends on Windows.
function(same name a b)
  execute_process(COMMAND ${CMAKE_COMMAND} -E compare_files ${ARGN} "${a}"
                          "${b}" RESULT_VARIABLE differ)
  if(NOT differ EQUAL 0)
    message(FATAL_ERROR "${name}: ${a} and ${b} differ")
  endif()
endfunction()

# One key's markdownDescription, from the hover file's text.
function(md_of key text)
  set(pattern "\"${key}\": [{][^\n]*\"markdownDescription\": \"[^\"]*\"")
  string(REGEX MATCH "${pattern}" line "${text}")
  set(md "${line}" PARENT_SCOPE)
endfunction()

# (a) written, and as committed.
set(H "${WORK}/h.json")
gen_run(a 0 hover --schema app.schema.json --report r.json --out "${H}")
same(a "${H}" "${DIR}/app.hover.json")
file(READ "${H}" hover)

# (b) server.port: the place that set it and the default it is set over,
# and not the value the report holds.
md_of("port" "${hover}")
expect(b_place "${md}" "set by `site.toml` at `site.toml:2`")
expect(b_default "${md}" "over the default `8080`")
expect(b_contract "${md}" "From `1` to `65535`")
expect_not(b_value "${md}" "9090")

# (c) db.password: its source, and nothing of its value or its place.
md_of("password" "${hover}")
expect(c_source "${md}" "set by `site.toml`[.]")
expect(c_sensitive "${md}" "Sensitive: its value is never shown")
expect_not(c_place "${md}" "site.toml:")
expect_not(c_value "${hover}" "hunter2|fnv1a|length")

# (d) a key the report does not hold says so.
md_of("key" "${hover}")
expect(d "${md}" "not set by any source in this report")

# (d2) a list: the report keeps it as tags.0, tags.1 and tags.count, so
# its origin is read from those, not from a key named tags.
md_of("tags" "${hover}")
expect(d2_source "${md}" "set by `site.toml`")
expect_not(d2_unset "${md}" "not set by any source")
expect_not(d2_value "${md}" "production|active")

# (e) `gen schema` writes what it wrote before the writer gained the member.
# It writes its file in text mode, so on Windows the lines end in CRLF.
set(S "${WORK}/schema.json")
execute_process(
  COMMAND "${GEN}" schema --from good.toml --title checkapp --out "${S}"
  WORKING_DIRECTORY "${DIR}/../gen_check"
  RESULT_VARIABLE rc
  OUTPUT_QUIET ERROR_QUIET)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "e: gen schema exited ${rc}")
endif()
same(e "${S}" "${DIR}/schema.golden.json" --ignore-eol)

# (f) a missing report is unusable input: exit 2, the file named, nothing
# written.
set(F "${WORK}/f.json")
gen_run(f 2 hover --schema app.schema.json --report none.json --out "${F}")
expect(f "${gen_err}" "none.json")
if(EXISTS "${F}")
  message(FATAL_ERROR "f: a schema was written for a report that is not there")
endif()

# (g) a refused value is named by its kind, never by its value, and the
# default stands.
gen_run(g 0 hover --schema app.schema.json --report refused.json)
md_of("port" "${gen_out}")
expect(g_default "${md}" "it is the default: no source sets it")
set(refused "from `base.toml` at `base.toml:2` was refused [(]range[)]")
expect(g_refused "${md}" "${refused}")
expect_not(g_value "${gen_out}" "70000")

# (h) the hover file read back is the contract: the reader takes its
# markdownDescription, and a file that held to the contract holds to it.
gen_run(h 0 check --schema "${H}" site.toml)
gen_run(h_refused 1 check --schema "${H}" base.toml)

# (i) the description is the same text, plain, for Taplo, which shows
# "description".
set(plain "\"description\": \"The port the server listens on[.] Default: 8080")
expect(i "${hover}" "${plain}")

# (j) a schema that cannot be read, and missing arguments, are exit 2.
gen_run(j_schema 2 hover --schema none.schema.json --report r.json)
gen_run(j_args 2 hover --schema app.schema.json)
