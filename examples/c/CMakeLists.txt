# The C examples: every one is C89, as the library is.
foreach(ex tier0 tier1 explain_demo)
  add_executable(${ex} ${ex}.c)
  target_link_libraries(${ex} PRIVATE configforge)
  set_target_properties(
    ${ex}
    PROPERTIES C_STANDARD 90
               C_STANDARD_REQUIRED ON
               C_EXTENSIONS OFF)
  configforge_apply_warnings(${ex})
  configforge_apply_analysis(${ex})
  add_test(NAME example.${ex} COMMAND ${ex})
endforeach()

add_executable(settings settings.c)
target_link_libraries(settings PRIVATE configforge)
set_target_properties(
  settings
  PROPERTIES C_STANDARD 90
             C_STANDARD_REQUIRED ON
             C_EXTENSIONS OFF)
configforge_apply_warnings(settings)
configforge_apply_analysis(settings)

# The whole lifecycle, driven from a script so that every line of the
# README's output is produced by the code rather than transcribed from
# it. Run in its own directory because it writes a file.
if(CF_WITH_WRITEBACK)
  add_test(NAME example.settings
           COMMAND ${CMAKE_COMMAND} -DSETTINGS=$<TARGET_FILE:settings> -P
                   ${CMAKE_CURRENT_SOURCE_DIR}/settings_test.cmake)
elseif(CF_WITH_JSON)
  add_test(NAME example.settings_readonly
           COMMAND ${CMAKE_COMMAND} -DSETTINGS=$<TARGET_FILE:settings>
                   -DREAD_ONLY=ON -P
                   ${CMAKE_CURRENT_SOURCE_DIR}/settings_test.cmake)
endif()

# The failure paths are part of the documentation too, so they are run
# and their exit status is asserted rather than described.
add_test(NAME example.tier1.range COMMAND tier1 --server.port=99999)
add_test(NAME example.tier1.typo COMMAND tier1 --server.pot=1)
add_test(NAME example.tier1.enum COMMAND tier1 --log.level=verbose)
set_tests_properties(example.tier1.range example.tier1.typo example.tier1.enum
                     PROPERTIES WILL_FAIL TRUE)

# --help is the contract's own text (cf_usage), so it is run and its lines
# are checked rather than described.
string(CONCAT tier1_help_expect
              "^Usage: tier1 \\[options\\]|||--help|||--server.port <int>|||"
              "range 1..65535|||--log.level <debug.info.warn>")
add_test(
  NAME example.tier1.help
  COMMAND
    ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:tier1>
    -DDIR=${CMAKE_CURRENT_BINARY_DIR}/tier1-help -DARGS=--help
    "-DEXPECT=${tier1_help_expect}" -P ${CF_EXAMPLE_EXPECT})

# One struct, one call (cf_load, D-256): the defaults with the command line over
# them, then the two refusals.
add_executable(fields fields.c)
target_link_libraries(fields PRIVATE configforge)
set_target_properties(
  fields
  PROPERTIES C_STANDARD 90
             C_STANDARD_REQUIRED ON
             C_EXTENSIONS OFF)
configforge_apply_warnings(fields)
configforge_apply_analysis(fields)
string(
  CONCAT fields_args "-E|||env|||APP_TOKEN=x|||$<TARGET_FILE:fields>"
         "|||--server.port=7000|||--server.timeout=2m|||--log.level=warn"
         "|||--server.allow=10.0.0.1|||--server.allow=::1")
add_test(
  NAME example.fields
  COMMAND
    ${CMAKE_COMMAND} -DEXE=${CMAKE_COMMAND} "-DARGS=${fields_args}"
    -DDIR=${CMAKE_CURRENT_BINARY_DIR}/fields-run
    "-DEXPECT=0.0.0.0:7000, warn, timeout 120000 ms, tls off, 2 allowed" -P
    ${CF_EXAMPLE_EXPECT})
add_test(NAME example.fields.required COMMAND fields)
add_test(NAME example.fields.range COMMAND fields --token=x
                                           --server.port=70000)
add_test(NAME example.fields.rule COMMAND fields --token=x
                                          --server.allow=everybody)
set_tests_properties(
  example.fields.required example.fields.range example.fields.rule
  PROPERTIES WILL_FAIL TRUE)

if(CF_WITH_MEMBERS)
  add_executable(tables tables.c)
  target_link_libraries(tables PRIVATE configforge)
  set_target_properties(
    tables
    PROPERTIES C_STANDARD 90
               C_STANDARD_REQUIRED ON
               C_EXTENSIONS OFF)
  configforge_apply_warnings(tables)
  configforge_apply_analysis(tables)
  string(CONCAT tables_args "--upstream.count=2|||--upstream.0.host=a"
                "|||--upstream.1.host=b|||--upstream.1.port=8080")
  add_test(
    NAME example.tables
    COMMAND
      ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:tables> "-DARGS=${tables_args}"
      -DDIR=${CMAKE_CURRENT_BINARY_DIR}/tables-run
      "-DEXPECT=2 upstream, a:80, b:8080" -P ${CF_EXAMPLE_EXPECT})
  add_test(NAME example.tables.required COMMAND tables --upstream.count=1)
  set_tests_properties(example.tables.required PROPERTIES WILL_FAIL TRUE)
endif()

# The examples docs/Guide.md walks through. Each is built in every build,
# so it compiles against any set of options, and run where the parts it
# uses are compiled in - checked for a clean exit and for the lines that
# show it did what its comment says (expect.cmake).
foreach(
  ex
  layers
  reload
  embedded
  schema
  mistakes
  secrets
  credentials
  plugins
  runtime
  references
  migration
  flags
  live
  tlv
  directives
  fingerprint_gate
  recipe_otel
  recipe_report
  start)
  add_executable(${ex} ${ex}.c)
  target_link_libraries(${ex} PRIVATE configforge)
  set_target_properties(
    ${ex}
    PROPERTIES C_STANDARD 90
               C_STANDARD_REQUIRED ON
               C_EXTENSIONS OFF)
  configforge_apply_warnings(${ex})
  configforge_apply_analysis(${ex})
endforeach()

# Approve a configuration by its SHA-256 fingerprint, refuse any other.
foreach(case ok refused)
  add_test(
    NAME example.fingerprint_gate.${case}
    COMMAND
      ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:fingerprint_gate> -DCASE=${case} -P
      ${CMAKE_CURRENT_SOURCE_DIR}/fingerprint_gate.cmake)
endforeach()

if(UNIX
   AND CF_WITH_INI
   AND CF_WITH_REPORT)
  add_executable(serve serve.c)
  target_link_libraries(serve PRIVATE configforge)
  set_target_properties(
    serve
    PROPERTIES C_STANDARD 90
               C_STANDARD_REQUIRED ON
               C_EXTENSIONS OFF)
  configforge_apply_warnings(serve)
  configforge_apply_analysis(serve)
  file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/serve-run/serve.ini
       "[server]\nport = 8080\n")
  example_expect(
    serve ${CMAKE_CURRENT_BINARY_DIR}/serve-run
    "the loop served one request: HTTP/1.0 200 OK" "its first key: ")
endif()

# start.c is docs/start/c.md's program (G-3, D-160): run as the page runs
# it, and held to every line of start.expected, the output the page shows
# (gate.start compares the page with that file).
add_test(
  NAME example.start
  COMMAND
    ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:start>
    -DDIR=${CMAKE_CURRENT_BINARY_DIR}/start-run
    -DEXPECT_FILE=${CMAKE_CURRENT_SOURCE_DIR}/start.expected
    -P ${PROJECT_SOURCE_DIR}/examples/start-exact.cmake)

# layers.c points the platform's system place at the directory that holds
# layers/ (cf_builder_app_files, D-124).
target_compile_definitions(layers
                           PRIVATE LAYERS_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")

if(CF_WITH_TOML
   AND CF_WITH_INI
   AND CF_WITH_DIR
   AND CF_WITH_DOTENV)
  # Read-only: it reads the files that ship beside it. macOS's system place is
  # a fixed path that cannot be pointed here, so there only the clean exit is
  # checked.
  if(APPLE)
    example_expect(layers ${CMAKE_CURRENT_SOURCE_DIR}/layers)
  else()
    example_expect(
      layers
      ${CMAKE_CURRENT_SOURCE_DIR}/layers
      "server.host = \"0.0.0.0\""
      "server.port = 9443"
      "server.workers = 12"
      "layers.conf.d +12 +selected +.*layers.conf.d.90-local.ini"
      "db.url = <sensitive"
      "log.level = \"warn\""
      "cache.size = 64"
      "source .*layers.config.toml. supplied nothing")
  endif()
endif()
if(CF_WITH_TOML)
  example_expect(
    reload
    ${CMAKE_CURRENT_BINARY_DIR}/reload-run
    "server.port: 8080 -> 9443"
    "db.password: changed, <sensitive>"
    "now on port 9443")
endif()
if(CF_WITH_IMAGE)
  example_expect(
    embedded ${CMAKE_CURRENT_BINARY_DIR}/embedded-run
    "channel 11, power 14 dBm, period 1000 ms"
    "firmware +11 +selected +release.ini:2:")
endif()
if(CF_WITH_REPORT AND CF_WITH_JSON)
  example_expect(
    schema
    ${CMAKE_CURRENT_BINARY_DIR}/schema-run
    "\"maximum\": 65535"
    "\"enum\": .\"debug\""
    "\"writeOnly\": true")
endif()

# What a user sees when the configuration is wrong: each message is the
# library's, so a change to one shows up here.
if(CF_WITH_INI)
  example_expect(
    mistakes
    ${CMAKE_CURRENT_BINARY_DIR}/mistakes-run
    "started: port 9000, log level info"
    "unknown key 'server.pot'; did you mean 'server.port'\\?"
    "server.port: 99999 is outside 1..65535"
    "log.level: not one of debug info warn error"
    "'db.url' is required and has no value"
    "rejected: \"lots\" is not a valid int"
    "started: cache.size 64")
  example_expect(
    runtime
    ${CMAKE_CURRENT_BINARY_DIR}/runtime-run
    "the request in flight still sees: info"
    "a new request sees: +debug"
    "admin +\"debug\" +selected"
    "service.ini \"info\" +shadowed"
    "0 workers: server.workers: 0 is outside 1..64"
    "still running with 4 workers")
endif()
# G-7: a reload's events as log records. What judges recipe_report's output is
# in examples/recipes.
if(CF_WITH_INI AND CF_WITH_LIVE)
  example_expect(
    recipe_otel
    ${CMAKE_CURRENT_BINARY_DIR}/recipe-otel-run
    "\"configforge.event\":\"key-changed\",\"configforge.key\":\"db.password\""
    "\"severityNumber\":9,.*\"configforge.event\":\"reload\""
    "\"severityNumber\":17,.*\"configforge.event\":\"reload-failed\"")
endif()
if(CF_WITH_INI AND CF_WITH_REPORT)
  example_expect(
    recipe_report ${CMAKE_CURRENT_BINARY_DIR}/recipe-report-run
    "\"mode\": \"blind\"" "\"server.port\"")
  example_expect(
    secrets
    ${CMAKE_CURRENT_BINARY_DIR}/secrets-run
    "with a password of 13 characters"
    "rejected: policy: 'db.password' may only be set from env"
    "db.password: changed, <sensitive>"
    "the password is not in it"
    "after free: still there"
    "after wipe: gone")
endif()
# systemd's credentials: the build makes the directory the variable names,
# since C89 cannot, and the suite sets the variable.
if(CF_WITH_DIR)
  set(CF_CREDS_DIR ${CMAKE_CURRENT_BINARY_DIR}/credentials-run/creds)
  file(MAKE_DIRECTORY ${CF_CREDS_DIR})
  file(WRITE ${CF_CREDS_DIR}/db.user "reporting\n")
  file(WRITE ${CF_CREDS_DIR}/MYAPP_DB__PASSWORD "s3cret-horse\n")
  example_expect(
    credentials
    ${CMAKE_CURRENT_BINARY_DIR}/credentials-run
    "db.user = reporting"
    "a password of 12 characters"
    "systemd credential db.user")
  set_tests_properties(
    example.credentials
    PROPERTIES
      ENVIRONMENT
      "CREDENTIALS_DIRECTORY=${CMAKE_CURRENT_BINARY_DIR}/credentials-run/creds")
endif()
if(CF_WITH_TOML)
  example_expect(
    plugins
    ${CMAKE_CURRENT_BINARY_DIR}/plugins-run
    "plugin auth: on"
    "plugins.auth.audiences = \\[\"web\", \"mobile\"\\]"
    "plugin cache: off"
    "plugins.ratelimit.per_minute = 600")
endif()

# One value made from others (D-10), the same lines in both languages.
if(CF_WITH_INI)
  example_expect(
    references
    ${CMAKE_CURRENT_BINARY_DIR}/references-run
    "url: https://web1:9443/"
    "selected, from .https://..server.host.:..server.port./."
    "with --server.host=web2, url: https://web2:9443/"
    "a cycle: server.(host|url): its references lead back to it")
endif()

# A service that lints itself before it serves: Doctor's rules as a
# library (cf_doctor.h), which exists when the tools are built.
if(TARGET configforge_doctor)
  add_executable(preflight preflight.c)
  target_link_libraries(preflight PRIVATE configforge_doctor)
  set_target_properties(
    preflight
    PROPERTIES C_STANDARD 90
               C_STANDARD_REQUIRED ON
               C_EXTENSIONS OFF)
  configforge_apply_warnings(preflight)
  configforge_apply_analysis(preflight)
  if(CF_WITH_INI
     AND CF_WITH_REPORT
     AND CF_WITH_JSON)
    example_expect(
      preflight
      ${CMAKE_CURRENT_BINARY_DIR}/preflight-run
      "preflight: CFD007 error db.password at argv.1."
      "refusing to serve"
      "preflight clean: serving on :9443, database db.internal")
  endif()
endif()

# Compressed input by the program's own zlib (Y-14): a composed codec
# whose repair inflates. zlib is the program's, never the library's, so
# the example uses system zlib except in MSan builds. Those may opt in to
# an instrumented static archive; never fall back to an uninstrumented one.
if(CF_WITH_TOML AND CF_WITH_COMPOSE)
  set(inflate_zlib "")
  if(CF_SANITIZE_MEMORY)
    if(CF_MSAN_ZLIB_PREFIX)
      set(zlib_archive "${CF_MSAN_ZLIB_PREFIX}/lib/libz.a")
      set(zlib_include "${CF_MSAN_ZLIB_PREFIX}/include")
      if(NOT EXISTS "${zlib_archive}" OR NOT EXISTS "${zlib_include}/zlib.h")
        message(FATAL_ERROR "CF_MSAN_ZLIB_PREFIX lacks the static zlib install")
      endif()
      add_library(cf_msan_zlib STATIC IMPORTED)
      set_target_properties(
        cf_msan_zlib
        PROPERTIES IMPORTED_LOCATION "${zlib_archive}"
                   INTERFACE_INCLUDE_DIRECTORIES "${zlib_include}")
      set(inflate_zlib cf_msan_zlib)
    endif()
  else()
    find_package(ZLIB)
    if(ZLIB_FOUND)
      set(inflate_zlib ZLIB::ZLIB)
    endif()
  endif()
  if(inflate_zlib)
    add_executable(inflate inflate.c)
    target_link_libraries(inflate PRIVATE configforge ${inflate_zlib})
    target_compile_definitions(
      inflate
      PRIVATE INFLATE_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data/app.toml.gz")
    set_target_properties(
      inflate
      PROPERTIES C_STANDARD 90
                 C_STANDARD_REQUIRED ON
                 C_EXTENSIONS OFF)
    configforge_apply_warnings(inflate)
    configforge_apply_analysis(inflate)
    example_expect(inflate ${CMAKE_CURRENT_BINARY_DIR}/inflate-run
                   "server.port = 8080")
  else()
    message(STATUS "usable zlib not found: examples/c/inflate.c is skipped")
  endif()
endif()

# A Windows application, its user's settings and the administrator's
# policy, both in the Registry. Built everywhere; its output is checked
# where there is a Registry to read.
add_executable(policy policy.c)
target_link_libraries(policy PRIVATE configforge)
set_target_properties(
  policy
  PROPERTIES C_STANDARD 90
             C_STANDARD_REQUIRED ON
             C_EXTENSIONS OFF)
configforge_apply_warnings(policy)
configforge_apply_analysis(policy)
if(WIN32)
  example_expect(
    policy
    ${CMAKE_CURRENT_BINARY_DIR}/policy-run
    "font 12, theme dark, channel stable"
    "policy +12 +selected"
    "nightly.  +rejected: policy: 'updatechannel' may only be set from policy")
  # It and policy_cpp write the same Registry key: one at a time, or a
  # parallel ctest has one read what the other is rewriting.
  set_tests_properties(example.policy PROPERTIES RESOURCE_LOCK
                                                 registry-ConfigForgeExample)
else()
  add_test(NAME example.policy COMMAND policy)
endif()

# Renaming a key without breaking the files written for the old name.
if(CF_WITH_INI)
  example_expect(
    migration
    ${CMAKE_CURRENT_BINARY_DIR}/migration-run
    "1. a file written for version 1"
    "connecting to db1.internal:5432"
    "app.ini:2:1 .as db.host."
    "connecting to db2.internal:5432"
    "3. a value in the old unit"
    "timeout of 30000 ms"
    "from database.timeout_s, converted"
    "4. one old address becomes two settings"
    "connecting to db3.internal:6432"
    "from address, converted"
    "old address still reads db3.internal:6432")
endif()

# A device's binary settings, read through a TLV layout the program gives
# (D-93): each value explained by the byte its tag starts at.
if(CF_WITH_TLV)
  example_expect(tlv ${CMAKE_CURRENT_BINARY_DIR}/tlv-run "net.port = 400"
                 "dev.cfg, byte 12")
endif()

# A file format of the program's own, through a codec it supplies: typed and
# refused by the contract, each value with its line.
example_expect(
  directives
  ${CMAKE_CURRENT_BINARY_DIR}/directives-run
  "port 8888, syslog on, user nobody"
  "listens on ::1"
  "listen.0 = .127.0.0.1"
  "selected +daemon.conf:4"
  "unknown key .prot.; did you mean .port.."
  "set at daemon.conf:1"
  "99999 is outside 1..65535"
  "daemon.conf:1: syslog takes yes or no")

# Feature flags: shipped off, a canary drop-in, an environment kill
# switch, and the flags discovered by iteration. The files are shared.
if(CF_WITH_INI AND CF_WITH_DIR)
  example_expect(
    flags
    ${CMAKE_CURRENT_SOURCE_DIR}/flags
    "new_checkout +on"
    "dark_mode +off"
    "search_v2 +off"
    "env +false +selected +SHOP_FEATURES__SEARCH_V2"
    "conf.d +true +shadowed +conf.d/50-canary.ini")
endif()

# A service that reloads itself (cf_live): applied, waiting for a
# restart, approved, refused. The C++ program says the same lines.
if(CF_WITH_INI AND CF_WITH_LIVE)
  example_expect(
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
endif()

# Guide: snapshot readers, signal handling, a pre-thread fork and an exec
# handoff. Native examples check their own result before exiting.
foreach(ex threads_requests sighup_reload fork_child image_child)
  add_executable(${ex} ${ex}.c)
  target_link_libraries(${ex} PRIVATE configforge)
  set_target_properties(
    ${ex}
    PROPERTIES C_STANDARD 90
               C_STANDARD_REQUIRED ON
               C_EXTENSIONS OFF)
  configforge_apply_warnings(${ex})
  configforge_apply_analysis(${ex})
endforeach()

if(UNIX)
  add_test(NAME example.fork_child COMMAND fork_child)
  find_package(Threads QUIET)
  if(CMAKE_USE_PTHREADS_INIT
     AND NOT CF_SINGLE_THREADED
     AND CF_WITH_LIVE)
    target_compile_definitions(threads_requests PRIVATE CF_EXAMPLE_PTHREADS=1)
    target_link_libraries(threads_requests PRIVATE Threads::Threads)
    add_test(NAME example.threads_requests COMMAND threads_requests)
  endif()
  if(CF_WITH_INI
     AND CF_WITH_LIVE
     AND NOT CF_PLATFORM STREQUAL "none")
    target_compile_definitions(sighup_reload PRIVATE CF_EXAMPLE_INI=1)
    add_test(NAME example.sighup_reload COMMAND sighup_reload)
  endif()
  if(CF_WITH_IMAGE AND NOT CF_PLATFORM STREQUAL "none")
    target_compile_definitions(image_child PRIVATE CF_EXAMPLE_IMAGE_FILE=1)
    if(CMAKE_CROSSCOMPILING AND CMAKE_CROSSCOMPILING_EMULATOR)
      add_test(NAME example.image_child
               COMMAND image_child --emulator ${CMAKE_CROSSCOMPILING_EMULATOR})
    elseif(NOT CMAKE_CROSSCOMPILING)
      add_test(NAME example.image_child COMMAND image_child)
    endif()
  endif()
endif()

# What the commands do with documents, from C (docs/Tools.md, "From C"): run
# beside the commands themselves. Every format it converts between is needed.
if(CF_WITH_DOM AND CF_WITH_EMIT)
  add_executable(documents documents.c)
  target_link_libraries(documents PRIVATE configforge)
  set_target_properties(
    documents
    PROPERTIES C_STANDARD 90
               C_STANDARD_REQUIRED ON
               C_EXTENSIONS OFF)
  configforge_apply_warnings(documents)
  configforge_apply_analysis(documents)
  if(TARGET configforge_codec
     AND TARGET configforge_diff
     AND CF_WITH_JSON
     AND CF_WITH_TOML
     AND CF_WITH_YAML
     AND CF_WITH_REAL
     AND NOT CF_PLATFORM STREQUAL "none"
     AND NOT CMAKE_CROSSCOMPILING)
    add_test(
      NAME example.documents
      COMMAND
        ${CMAKE_COMMAND} -DDOCUMENTS=$<TARGET_FILE:documents>
        -DCODEC=$<TARGET_FILE:configforge_codec>
        -DDIFF=$<TARGET_FILE:configforge_diff>
        -DDIR=${CMAKE_CURRENT_BINARY_DIR}/documents-run -P
        ${CMAKE_CURRENT_SOURCE_DIR}/documents_test.cmake)
  endif()
endif()
