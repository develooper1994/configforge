# `gen build` (Y-24 to Y-26: D-205, D-206, D-207): files made one
# configuration by rank, and written. Run with -DGEN=<configforge-gen>
# -DDOCTOR=<configforge-doctor> -DWORK=<a directory of its own>, and
# -DLOAD=<load_image> when the build has images.
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
set(DIR "${CMAKE_CURRENT_LIST_DIR}")

# run(<name> <expected-exit> <arg>...): sets out and err.
function(run name expected)
  execute_process(
    COMMAND "${GEN}" build --schema app.schema.json ${ARGN}
    WORKING_DIRECTORY "${DIR}"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE o
    ERROR_VARIABLE e)
  if(NOT "${rc}" STREQUAL "${expected}")
    message(
      FATAL_ERROR "${name}: expected exit ${expected}, got ${rc}\n${o}${e}")
  endif()
  set(out "${o}" PARENT_SCOPE)
  set(err "${e}" PARENT_SCOPE)
endfunction()

function(has name text needle)
  string(FIND "${text}" "${needle}" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "${name}: no '${needle}' in\n${text}")
  endif()
endfunction()

function(has_not name text needle)
  string(FIND "${text}" "${needle}" at)
  if(NOT at EQUAL -1)
    message(FATAL_ERROR "${name}: unexpected '${needle}' in\n${text}")
  endif()
endfunction()

function(same name a b)
  file(SHA256 "${a}" x)
  file(SHA256 "${b}" y)
  if(NOT x STREQUAL y)
    message(FATAL_ERROR "${name}: ${a} and ${b} differ")
  endif()
endfunction()

set(base --source defaults.toml=sys-file)
set(site --source site.toml=user-file)
set(both ${base} ${site} --runtime none)

# The stronger rank wins in either order of the options, and the same inputs
# give the same bytes.
foreach(target json report)
  run(order 0 ${both} --target ${target} --out "${WORK}/a.${target}")
  run(order 0 ${site} ${base} --runtime none --target ${target} --out
      "${WORK}/b.${target}")
  if(target STREQUAL "json")
    same(order "${WORK}/a.json" "${WORK}/b.json")
  endif()
  run(twice 0 ${both} --target ${target} --out "${WORK}/c.${target}")
  same(twice "${WORK}/a.${target}" "${WORK}/c.${target}")
endforeach()
file(READ "${WORK}/a.json" json)
has(rank "${json}" "\"port\": 9000")
has(rank "${json}" "\"host\": \"a.example\"")
run(stdout 0 ${both} --target json)
if(NOT out STREQUAL json)
  message(FATAL_ERROR "stdout and --out differ:\n${out}")
endif()
# Of two at one rank the later wins, as `gen check` reads its files.
run(equal 0 --source defaults.toml=user-file ${site} --target json)
has(equal "${out}" "\"port\": 9000")
run(equal 0 ${site} --source defaults.toml=user-file --target json)
has(equal "${out}" "\"port\": 8080")

# A rule across keys (Y-30-m) is refused at build time as at start-up, with
# both places, and is in the C and the JSON the generator writes.
file(
  WRITE "${WORK}/rules.schema.json"
  [=[{"type": "object", "properties": {
  "tls": {"properties": {"on": {"type": "boolean"}, "cert":
    {"type": "string", "x-env": ["TLS_CERT"]}}},
  "pool": {"properties": {"min": {"type": "integer"}, "max": {"type": "integer"}},
    "x-configforge-atleast": {"key": "max", "other": "min"}},
  "url": {"type": "string"}, "host": {"type": "string"}},
 "not": {"required": ["url", "host"]},
 "if": {"properties": {"tls": {"properties": {"on": {"const": true}},
    "required": ["on"]}}, "required": ["tls"]},
 "then": {"properties": {"tls": {"required": ["cert"]}}, "required": ["tls"]}}
]=])
file(WRITE "${WORK}/pool.toml" "[pool]\nmin = 3\nmax = 2\n")
file(WRITE "${WORK}/tls.toml" "tls.on = true\n")
file(WRITE "${WORK}/cert.toml" "tls.cert = \"c.pem\"\n")
function(run_rules name expected needle)
  execute_process(
    COMMAND "${GEN}" ${ARGN} --schema rules.schema.json
    WORKING_DIRECTORY "${WORK}"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE o
    ERROR_VARIABLE e)
  if(NOT "${rc}" STREQUAL "${expected}")
    message(FATAL_ERROR "rules ${name}: exit ${rc}, not ${expected}\n${o}${e}")
  endif()
  has("rules ${name}" "${o}" "${needle}")
endfunction()
run_rules(pool 1 "'pool.max' (pool.toml:3:7) must be at least 'pool.min' (pool.toml:2:7)"
          build --source pool.toml=user-file --target json)
run_rules(tls 1 "'tls.on' (tls.toml:1:10) has a value that requires 'tls.cert'" build
          --source tls.toml=user-file --target json)
run_rules(held 0 "c.pem" build --source tls.toml=user-file --source
          cert.toml=sys-file --target json)
run_rules(open 0 "\"on\": true" build --source tls.toml=user-file --target json
          --runtime cli)
run_rules(c 0 "cf_builder_relation(b, CF_REL_AT_LEAST, \"pool.max\", related_0, 1, NULL"
          --name app)
run_rules(json 0 "\"kind\": \"if_equals\", \"key\": \"tls.on\"" --lang
          contract-json)
run_rules(most 0 "\"kind\": \"at_most_one\", \"key\": \"url\"" --lang
          contract-json)
# A variable of a chosen name (Y-63) is in each of them too, and in the page.
run_rules(env_c 0 "cf_builder_env_name(b, \"tls.cert\", \"TLS_CERT\")" --name app)
run_rules(env_json 0 "\"env\": [\"TLS_CERT\"]" --lang contract-json)
run_rules(env_man 0 "TLS_CERT" --lang man --name app)

# Every error of the files with its place (Y-28), as lines and as JSON.
file(WRITE "${WORK}/many.toml"
     "[server]\nport = 70000\nprot = 1\n[pool]\nmin = \"x\"\n[db]\npassword = 5\n")
file(
  WRITE "${WORK}/many.schema.json"
  [=[{"type": "object", "additionalProperties": false, "properties": {
  "server": {"additionalProperties": false, "properties":
    {"port": {"type": "integer", "maximum": 65535},
     "old": {"type": "string", "deprecated": true}}},
  "pool": {"properties": {"min": {"type": "integer"}}},
  "db": {"properties": {"password": {"type": "string", "writeOnly": true}}}}}
]=])
function(run_many name expected file)
  execute_process(
    COMMAND "${GEN}" ${ARGN} --schema many.schema.json
    WORKING_DIRECTORY "${WORK}"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE o
    ERROR_VARIABLE e)
  file(READ "${DIR}/${file}" want)
  string(REPLACE "\r\n" "\n" want "${want}")
  string(REPLACE "\r\n" "\n" o "${o}")
  if(NOT "${rc}" STREQUAL "${expected}" OR NOT o STREQUAL want)
    message(FATAL_ERROR "many ${name}: exit ${rc}, not ${expected}\n${o}${e}")
  endif()
endfunction()
run_many(lines 1 many.txt check --all many.toml)
run_many(json 1 many.json check --json many.toml)
run_many(build 1 many.json build --json --source many.toml=user-file --target
         json --out many.out.json)
if(EXISTS "${WORK}/many.out.json")
  message(FATAL_ERROR "many: a refused build wrote its target")
endif()
file(WRITE "${WORK}/old.toml" "server.old = \"x\"\n")
run_many(warned 0 many_warned.json check --json old.toml)
run_many(written 0 many_warned.json build --json --source old.toml=user-file
         --target json --out many.out.json --runtime none)
if(NOT EXISTS "${WORK}/many.out.json")
  message(FATAL_ERROR "many: a warning kept the target from being written")
endif()
run(json_stdout 2 ${site} --target json --json)
has(json_stdout "${err}" "give the target --out")

# A report names the source and the place, and is one Doctor reads.
file(READ "${WORK}/a.report" report)
has(report "${report}" "site.toml:2")
has(report "${report}" "\"predicted\": true")
has(report "${report}" "\"generated\": null")
has(report "${report}" "\"name\": \"buildapp\"")
if(DOCTOR) # a build may have gen alone (CF_TOOLS)
  execute_process(
    COMMAND "${DOCTOR}" lint "${WORK}/a.report"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE o
    ERROR_VARIABLE e)
  if(rc EQUAL 2)
    message(FATAL_ERROR "doctor does not read the report:\n${o}${e}")
  endif()
endif()

# What the contract refuses is 1 and writes nothing; what cannot be used is 2.
run(bad 1 --source bad.toml=user-file --target json --out "${WORK}/bad.json")
has(bad "${out}" "server.port")
if(EXISTS "${WORK}/bad.json")
  message(FATAL_ERROR "bad: a refused configuration was written")
endif()
run(rank_name 2 --source site.toml=foo --target json)
has(rank_name "${err}" "unknown rank 'foo'")
run(default_rank 2 --source site.toml=default --target json)
run(no_rank 2 --source site.toml --target json)
run(target 2 ${site} --target html)
has(target "${err}" "unknown target 'html'")
run(image_stdout 2 ${site} --target image)
has(image_stdout "${err}" "give --out")
run(missing 2 --source none.toml=user-file --target json)
run(no_source 2 --target json)
# Two outputs that are one file, or an output that is an input, are refused
# before anything is written; so is a path too long to be replaced whole.
run(one_file 2 ${both} --target json --out "${WORK}/one" --manifest
    "${WORK}/one")
has(one_file "${err}" "would be written over")
run(one_file 2 ${both} --target json --out "${WORK}/one" --manifest
    "${WORK}/../gen_build_work/./one")
if(EXISTS "${WORK}/one")
  message(FATAL_ERROR "one_file: written though refused")
endif()
configure_file("${DIR}/site.toml" "${WORK}/in.toml" COPYONLY)
run(over_input 2 --source "${WORK}/in.toml=user-file" --target json --out
    "${WORK}/in.toml")
same(over_input "${DIR}/site.toml" "${WORK}/in.toml")
if(UNIX)
  run(devices 0 ${both} --target json --out /dev/null --manifest /dev/null)
  string(REPEAT "./" 300 dots)
  file(WRITE "${WORK}/kept" "kept")
  run(long 2 ${both} --target json --out "${WORK}/${dots}kept")
  has(long "${err}" "too long")
  file(READ "${WORK}/kept" kept)
  if(NOT kept STREQUAL "kept")
    message(FATAL_ERROR "long: the file was touched")
  endif()
endif()
# A build that sets nothing is an empty document in the formats that have one.
file(WRITE "${WORK}/nothing.toml" "# nothing\n")
foreach(target json yaml toml ini)
  run(nothing 0 --source "${WORK}/nothing.toml=user-file" --runtime cli --target
      ${target} --out "${WORK}/nothing.out")
  if(NOT EXISTS "${WORK}/nothing.out")
    message(FATAL_ERROR "nothing: ${target} is not written")
  endif()
  file(REMOVE "${WORK}/nothing.out")
endforeach()
run(twice_target 2 ${site} --target json --target toml)
execute_process(
  COMMAND "${GEN}" build --source site.toml=user-file --target json
  WORKING_DIRECTORY "${DIR}"
  RESULT_VARIABLE rc
  OUTPUT_QUIET ERROR_QUIET)
if(NOT rc EQUAL 2)
  message(FATAL_ERROR "no --schema: expected exit 2, got ${rc}")
endif()

# The keys left to the run (D-206). server.port is required and has no "env".
set(host --source host.toml=user-file --target json)
run(open 0 ${host} --runtime env,cli)
has_not(open "${out}" "port")
run(never 1 ${host} --runtime env)
has(never "${out}" "'server.port' is required, no source gives it")
run(never_none 1 ${host} --runtime none)
has(never_none "${out}" "(none) may")
run(strict 1 ${host})
has(strict "${err}" "no --runtime given")
has(strict "${out}" "'server.port' is required and has no value")
run(template 1 --source open.toml=user-file --runtime cli --target json)
has(template "${out}" "server.url: \${server.port} names a key with no value")
run(
  template_set
  0
  ${base}
  --source
  open.toml=user-file
  --runtime
  cli
  --target
  json)
has(template_set "${out}" "http://a.example:8080/")
run(sealed 0 ${both} --target json --verbose)
has(sealed "${err}" "sealed: server.port")
run(sealed 0 ${base} ${site} --runtime cli --target json --verbose)
has(sealed "${err}" "sealed: tls.cert")
has_not(sealed "${err}" "sealed: server.port")
run(runtime_name 2 ${site} --target json --runtime env,foo)

# Defaults and secrets stay out unless asked for (D-207).
run(defaults 0 ${site} --target json)
has_not(defaults "${out}" "localhost")
has_not(defaults "${out}" "workers")
run(defaults 0 ${site} --target json --include defaults)
has(defaults "${out}" "localhost")
set(secret --source secret.toml=user-file)
run(secret 1 ${secret} --target json)
has(secret "${out}" "'db.password' is sensitive")
has_not(secret "${out}" "example-only")
run(secret_asked 0 ${secret} --target json --include secrets)
has(secret_asked "${out}" "example-only")
has(secret_asked "${err}" "warning: 'db.password'")
run(secret_report 0 ${secret} --target report)
has_not(secret_report "${out}" "example-only")

# The manifest (D-210): what went in, what is left to the run, what came out.
set(ENV{SOURCE_DATE_EPOCH})
run(manifest 0 ${both} --target json --profile p --out "${WORK}/m.json"
    --manifest "${WORK}/m1")
run(manifest 0 ${both} --target json --profile p --out "${WORK}/m.json"
    --manifest "${WORK}/m2")
same(manifest "${WORK}/m1" "${WORK}/m2")
file(READ "${WORK}/m1" manifest)
file(SHA256 "${DIR}/defaults.toml" sum_defaults)
file(SHA256 "${DIR}/site.toml" sum_site)
file(SHA256 "${DIR}/app.schema.json" sum_schema)
file(SHA256 "${WORK}/m.json" sum_out)
foreach(
  line
  "  \"manifest_version\": 1,\n  \"configforge\": \""
  "\"profile\": \"p\""
  "{\"path\": \"defaults.toml\", \"rank\": \"sys-file\", \"sha256\": \"${sum_defaults}\"},"
  "{\"path\": \"site.toml\", \"rank\": \"user-file\", \"sha256\": \"${sum_site}\"}\n"
  "\"contract\": {\"path\": \"app.schema.json\", \"sha256\": \"${sum_schema}\"}"
  "\"open\": [],"
  "\"sealed\": [\"server.host\", \"server.port\", "
  "\"output\": {\"target\": \"json\", "
  "\"sha256\": \"${sum_out}\"}"
  "\"source_date_epoch\": null\n}\n")
  has(manifest "${manifest}" "${line}")
endforeach()
set(ENV{SOURCE_DATE_EPOCH} 1700000000)
run(manifest_open 0 ${host} --runtime cli --manifest "${WORK}/m3")
unset(ENV{SOURCE_DATE_EPOCH})
file(READ "${WORK}/m3" manifest)
has(manifest_open "${manifest}" "\"open\": [\"db.password\", \"server.port\"")
has(manifest_open "${manifest}" "\"path\": null")
has(manifest_open "${manifest}" "\"source_date_epoch\": 1700000000")
run(manifest_unknown 0 ${site} --target json --manifest "${WORK}/m4")
file(READ "${WORK}/m4" manifest)
has(manifest_unknown "${manifest}" "\"open\": null")
run(manifest_place 2 ${site} --target json --manifest-in-image)

# The image, read back and held to the same files read by the library.
if(LOAD)
  foreach(what configured defaults)
    set(include "")
    if(what STREQUAL "defaults")
      set(include --include defaults)
    endif()
    run(image 0 ${both} --target image ${include} --out "${WORK}/${what}.cfgb")
    run(image 0 ${both} --target image ${include} --out "${WORK}/again.cfgb")
    same(image "${WORK}/${what}.cfgb" "${WORK}/again.cfgb")
    execute_process(
      COMMAND "${LOAD}" ${what} "${WORK}/${what}.cfgb" app.schema.json
              defaults.toml site.toml
      WORKING_DIRECTORY "${DIR}"
      RESULT_VARIABLE rc
      OUTPUT_VARIABLE o
      ERROR_VARIABLE e)
    if(NOT rc EQUAL 0)
      message(FATAL_ERROR "load_image ${what}: ${rc}\n${o}${e}")
    endif()
  endforeach()
  # With its candidates it is larger, and holds the place each came from.
  run(chain 0 ${both} --target image --include provenance --out
      "${WORK}/chain.cfgb")
  file(STRINGS "${WORK}/chain.cfgb" places REGEX "site.toml:2")
  if(NOT places)
    message(FATAL_ERROR "chain: no place in the image")
  endif()
  # The manifest inside: its digest is that of the image without it (D-213),
  # and the image is read as the other is.
  run(inside 0 ${both} --target image --manifest-in-image --manifest
      "${WORK}/inside.json" --out "${WORK}/inside.cfgb")
  file(READ "${WORK}/inside.json" manifest)
  file(SHA256 "${WORK}/configured.cfgb" sum_image)
  has(inside "${manifest}" "\"sha256\": \"${sum_image}\"}")
  execute_process(
    COMMAND "${LOAD}" configured "${WORK}/inside.cfgb" app.schema.json
            defaults.toml site.toml "${WORK}/inside.json"
    WORKING_DIRECTORY "${DIR}"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE o
    ERROR_VARIABLE e)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "inside: ${rc}\n${o}${e}")
  endif()
  run(chain_target 2 ${both} --target json --include provenance)
  run(image_secret 1 ${secret} --target image --out "${WORK}/secret.cfgb")
  if(EXISTS "${WORK}/secret.cfgb")
    message(FATAL_ERROR "image_secret: written though refused")
  endif()
endif()

# A build file (Y-32-m, D-212): the same outputs as the options give, every
# path relative to the file, wherever the command is run.
foreach(name app.schema.json defaults.toml site.toml build.toml)
  file(COPY "${DIR}/${name}" DESTINATION "${WORK}/file")
endforeach()
function(run_file name expected needle)
  execute_process(
    COMMAND "${GEN}" build --file file/${name} ${ARGN}
    WORKING_DIRECTORY "${WORK}"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE o
    ERROR_VARIABLE e)
  if(NOT "${rc}" STREQUAL "${expected}")
    message(
      FATAL_ERROR "file ${name}: expected exit ${expected}, got ${rc}\n${o}${e}")
  endif()
  if(needle)
    has("file ${name}" "${o}${e}" "${needle}")
  endif()
endfunction()

set(run_ranks --runtime env,cli)
run_file(build.toml 0 "")
run(beside 0 ${base} ${site} ${run_ranks} --target json --out
    "${WORK}/beside.json")
same(file "${WORK}/beside.json" "${WORK}/file/app.json")
if(NOT EXISTS "${WORK}/file/report.json")
  message(FATAL_ERROR "file: the second target is not written")
endif()
file(READ "${WORK}/file/app.manifest.json" manifest)
has(file "${manifest}" "\"path\": \"defaults.toml\"")
has(file "${manifest}" "\"path\": \"app.json\"")

# What a source includes is an input: the manifest names it, and no output of
# the build goes over it, whichever target it is of.
file(WRITE "${WORK}/file/more.toml" "[server]\nport = 7001\n")
file(WRITE "${WORK}/file/site.cfx.toml" "\"$include\" = \"more.toml\"\n")
file(READ "${DIR}/build.toml" text)
string(REPLACE "\"site.toml\"" "\"site.cfx.toml\"" text "${text}")
file(WRITE "${WORK}/file/includes.toml" "${text}")
if(NOT INCLUDE)
  run_file(includes.toml 2 "CF_WITH_INCLUDE")
  message(STATUS "gen build: every output as expected; no include in this build")
  return()
endif()
run_file(includes.toml 0 "")
file(READ "${WORK}/file/app.manifest.json" manifest)
file(SHA256 "${WORK}/file/more.toml" sum)
has(includes "${manifest}"
    "\"path\": \"more.toml\", \"rank\": \"user-file\", \"sha256\": \"${sum}\"")
foreach(out app.json app.manifest.json report.json)
  string(REPLACE "\"${out}\"" "\"./more.toml\"" over "${text}")
  file(WRITE "${WORK}/file/over.toml" "${over}")
  file(REMOVE "${WORK}/file/app.json")
  run_file(over.toml 2 "would be written over")
  file(SHA256 "${WORK}/file/more.toml" left)
  if(NOT left STREQUAL sum OR EXISTS "${WORK}/file/app.json")
    message(FATAL_ERROR "includes: ${out} was written over an included file")
  endif()
endforeach()
# What it watches and did not read is none: a file that may be absent, and the
# directory of a "*".
file(WRITE "${WORK}/file/site.cfx.toml"
     "\"$include\" = \"mor*.toml\"\n[server]\n\"$include\" = \"gone.toml?\"\n")
run_file(includes.toml 0 "")
file(READ "${WORK}/file/app.manifest.json" manifest)
has(includes "${manifest}"
    "\"path\": \"more.toml\", \"rank\": \"user-file\", \"sha256\": \"${sum}\"")
if(manifest MATCHES "gone|\"path\": \"[.]?\"")
  message(FATAL_ERROR "includes: the manifest names what was not read\n${manifest}")
endif()

# The file is the whole description, and a mistake in it has its place. No
# target is written when one of them cannot be read.
run_file(build.toml 2 "gen build" --verbose)
file(READ "${DIR}/build.toml" good)
function(run_bad name from to needle)
  string(REPLACE "${from}" "${to}" text "${good}")
  if(text STREQUAL good)
    message(FATAL_ERROR "bad ${name}: '${from}' is not in build.toml")
  endif()
  file(WRITE "${WORK}/file/${name}.toml" "${text}")
  file(REMOVE "${WORK}/file/app.json")
  run_file(${name}.toml 2 "${needle}")
  if(EXISTS "${WORK}/file/app.json")
    message(FATAL_ERROR "bad ${name}: a target was written")
  endif()
endfunction()
run_bad(rank "\"user-file\"" "\"user-fil\"" "rank.toml:11:8: source.1.rank")
run_bad(key "kind = \"report\"" "kid = \"report\"" "key.toml:21:7: unknown key")
run_bad(kind "kind = \"report\"" "kind = \"xxx\"" "target 1, 'the report'")
run_bad(collide "out = \"report.json\"" "out = \"app.json\""
        "would be written over")
run_bad(collide_manifest "out = \"report.json\"" "out = \"./app.manifest.json\""
        "would be written over")
run_bad(itself "out = \"report.json\"" "out = \"itself.toml\""
        "would be written over")
run_bad(schema "schema = \"app.schema.json\"" "" "'schema' is required")
run_bad(path "path = \"site.toml\"" "" "'source.1.path' is required")
run_bad(twice "[\"env\"" "[\"envs\"" "runtime")

# A target the contract refuses stops the run; those before it are written.
file(WRITE "${WORK}/file/bad.toml" "server.port = \"x\"\n")
string(REPLACE "\"site.toml\"" "\"bad.toml\"" text "${good}")
file(WRITE "${WORK}/file/refused.toml" "${text}")
run_file(refused.toml 1 "target 0, 'for people', failed")
string(REPLACE "out = \"report.json\"" "out = \"no/such/report.json\"" text
               "${good}")
file(WRITE "${WORK}/file/second.toml" "${text}")
file(REMOVE "${WORK}/file/app.json")
run_file(second.toml 2 "target 1, 'the report', failed")
same(second "${WORK}/beside.json" "${WORK}/file/app.json")
