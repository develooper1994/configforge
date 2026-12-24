# The Rust examples: the C ones through the binding in bindings/rust,
# run with cargo and checked for the same lines as their C twins. Cargo
# compiles the library again, from this checkout, with the versions
# Cargo.lock pins (--locked), into a target directory inside this build.
find_program(CARGO_EXE cargo)
if(NOT CARGO_EXE)
  message(STATUS "CF_RUST: cargo not found; the Rust examples are not run")
  return()
endif()

set(manifest ${CMAKE_SOURCE_DIR}/bindings/rust/Cargo.toml)
set(target ${CMAKE_CURRENT_BINARY_DIR}/target)

# Register a run of one Rust example under cargo.
#
# ~~~
# rust_expect(<example> <working-dir> <regex>...)
# ~~~
function(rust_expect name dir)
  string(REPLACE ";" "|||" wanted "${ARGN}")
  set(args
      "-E|||env|||CARGO_TARGET_DIR=${target}|||${CARGO_EXE}|||run|||--locked"
      "|||--quiet|||--manifest-path|||${manifest}|||--example|||${name}")
  string(REPLACE ";" "" args "${args}")
  add_test(NAME example.${name}_rust
           COMMAND ${CMAKE_COMMAND} -DEXE=${CMAKE_COMMAND} "-DARGS=${args}"
                   -DDIR=${dir} "-DEXPECT=${wanted}" -P ${CF_EXAMPLE_EXPECT})
  set_tests_properties(example.${name}_rust PROPERTIES RUN_SERIAL TRUE)
endfunction()

rust_expect(tier0 ${CMAKE_CURRENT_BINARY_DIR}/tier0-run "tls=off")

# The program's own struct in one call; an argument has no separator in it.
set(settings_args
    "-E|||env|||CARGO_TARGET_DIR=${target}|||SETTINGS_TOKEN=hunter2|||${CARGO_EXE}"
    "|||run|||--locked|||--quiet|||--manifest-path|||${manifest}|||--example"
    "|||settings|||--|||--server.timeout=2m")
string(REPLACE ";" "" settings_args "${settings_args}")
add_test(
  NAME example.settings_rust
  COMMAND
    ${CMAKE_COMMAND} -DEXE=${CMAKE_COMMAND} "-DARGS=${settings_args}"
    -DDIR=${CMAKE_CURRENT_BINARY_DIR}/tier0-run
    "-DEXPECT=token: <secret>|||port: 8080, timeout: 120s|||log: Info, workers: None"
    -P ${CF_EXAMPLE_EXPECT})
set_tests_properties(example.settings_rust PROPERTIES RUN_SERIAL TRUE)

# Tie the entire output to the corresponding tested guide.
set(start_args
    "-E|||env|||CARGO_TARGET_DIR=${target}|||${CARGO_EXE}|||run|||--locked"
    "|||--quiet|||--manifest-path|||${manifest}|||--example|||start|||--")
string(REPLACE ";" "" start_args "${start_args}")
add_test(
  NAME example.start_rust
  COMMAND
    ${CMAKE_COMMAND} "-DEXE=${CMAKE_COMMAND}" "-DEXAMPLE_PREFIX=${start_args}"
    "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/start-run"
    "-DEXPECT_FILE=${CMAKE_CURRENT_SOURCE_DIR}/start.expected" -P
    "${CMAKE_SOURCE_DIR}/examples/start-exact.cmake")
set_tests_properties(example.start_rust PROPERTIES RUN_SERIAL TRUE)
rust_expect(
  layers
  ${CMAKE_SOURCE_DIR}/examples/c/layers
  "server.host = \"0.0.0.0\""
  "server.port = 9443"
  "server.workers = 12"
  "conf.d +12 +selected +conf.d/90-local.ini"
  "db.url = <sensitive"
  "log.level = \"warn\""
  "cache.size = 64")
rust_expect(
  mistakes
  ${CMAKE_CURRENT_BINARY_DIR}/mistakes-run
  "started: port 9000, log level info"
  "unknown key 'server.pot'; did you mean 'server.port'\\?"
  "server.port: 99999 is outside 1..65535"
  "log.level: not one of debug info warn error"
  "'db.url' is required and has no value"
  "rejected: \"lots\" is not a valid int"
  "started: cache.size 64")
rust_expect(
  runtime
  ${CMAKE_CURRENT_BINARY_DIR}/runtime-run
  "the request in flight still sees: info"
  "a new request sees: +debug"
  "admin +\"debug\" +selected"
  "service.ini \"info\" +shadowed"
  "0 workers: server.workers: 0 is outside 1..64"
  "still running with 4 workers")
rust_expect(
  references
  ${CMAKE_CURRENT_BINARY_DIR}/references-run
  "url: https://web1:9443/"
  "selected, from .https://..server.host.:..server.port./."
  "with --server.host=web2, url: https://web2:9443/"
  "a cycle: server.(host|url): its references lead back to it")
rust_expect(
  flags
  ${CMAKE_SOURCE_DIR}/examples/c/flags
  "new_checkout +on"
  "dark_mode +off"
  "search_v2 +off"
  "env +false +selected +SHOP_FEATURES__SEARCH_V2"
  "conf.d +true +shadowed +conf.d/50-canary.ini")

# The reloading gateway: the same lines as live.c.
rust_expect(
  live
  ${CMAKE_CURRENT_BINARY_DIR}/live-run
  "1. reload: swapped"
  "serving on :8080, log debug, 600"
  "waiting for a restart: server.port"
  "running +8080 +selected"
  "gateway.ini 9443 +shadowed"
  "limit.per_minute: 600 -> 60"
  "operator: approved"
  "serving on :8080, log info, 60 requests"
  "3. reload refused: limit.per_minute: .lots. is not a valid int"
  "4. reload on probation: swapped"
  "serving on :8080, log info, 6 requests"
  "rolled back: errors doubled"
  "serving on :8080, log info, 600 requests"
  "the same file again: unchanged")

# The binding's own tests and its documentation's examples, under cargo.
add_test(NAME rust.cargo_test
         COMMAND ${CMAKE_COMMAND} -E env CARGO_TARGET_DIR=${target}
                 ${CARGO_EXE} test --locked --quiet --manifest-path ${manifest})
add_test(
  NAME rust.cargo_test_serde
  COMMAND ${CMAKE_COMMAND} -E env CARGO_TARGET_DIR=${target} ${CARGO_EXE} test --locked
          --quiet --features serde --manifest-path ${manifest})
set_tests_properties(rust.cargo_test rust.cargo_test_serde PROPERTIES RUN_SERIAL TRUE)
