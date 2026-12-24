# The .NET binding's tests (M-3, D-172). Nothing is built here: dotnet test
# builds the assembly and its tests, and the assembly loads the library from
# CONFIGFORGE_NATIVE_DIR, the shared build's directory. Run where there is a
# shared build and a .NET SDK; skipped otherwise, with CI as the proof (M-4).
# The binding refuses a single-threaded library, and one of its tests reads a
# JSON file.
find_program(DOTNET_EXE dotnet)
if(DOTNET_EXE
   AND CF_WITH_JSON
   AND NOT CF_SINGLE_THREADED)
  add_test(
    NAME dotnet.test
    COMMAND
      ${CMAKE_COMMAND} -E env
      CONFIGFORGE_NATIVE_DIR=$<TARGET_FILE_DIR:configforge>
      DOTNET_CLI_TELEMETRY_OPTOUT=1 DOTNET_NOLOGO=1 ${DOTNET_EXE} test
      ${CMAKE_CURRENT_SOURCE_DIR}/ConfigForge.Tests --nologo -p:RestoreLockedMode=true
      --artifacts-path ${CMAKE_CURRENT_BINARY_DIR}/artifacts)
  # The trimming and AOT analyzers over the two assemblies, a warning an
  # error (Y-55). Their package is the SDK's own, so nothing is locked here.
  add_test(
    NAME dotnet.trim
    COMMAND
      ${CMAKE_COMMAND} -E env DOTNET_CLI_TELEMETRY_OPTOUT=1 DOTNET_NOLOGO=1
      ${DOTNET_EXE} build
      ${CMAKE_CURRENT_SOURCE_DIR}/ConfigForge.Extensions.Configuration --nologo
      -p:CheckTrimming=true --artifacts-path
      ${CMAKE_CURRENT_BINARY_DIR}/trim)
  # dotnet restores (locked to packages.lock.json) and builds into the
  # artifacts path; one run at a time.
  set_tests_properties(dotnet.test dotnet.trim PROPERTIES RUN_SERIAL TRUE)
endif()
