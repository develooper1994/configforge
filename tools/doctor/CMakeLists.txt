# Doctor's program: the rules are the library's (doctor/, cf_doctor.h), and this is
# a command line around it, with nothing of the library's internal tier (D-345).
add_executable(
  doctor
  doctor.c
  adapters.c
  git.c
  spring.c
  dotnet.c
  systemd.c
  pull.c
  ../args.c)
target_link_libraries(doctor PRIVATE ConfigForge::configforge_doctor)
if(MINGW)
  target_link_libraries(doctor PRIVATE -municode) # args.c has wmain
endif()
set_target_properties(
  doctor
  PROPERTIES C_STANDARD 90
             C_STANDARD_REQUIRED ON
             C_EXTENSIONS OFF
             OUTPUT_NAME configforge-doctor
             RUNTIME_OUTPUT_DIRECTORY ${CF_TOOLS_DIR})
configforge_apply_warnings(doctor)
configforge_apply_hardening(doctor)
configforge_apply_analysis(doctor)

# In a Windows shared build the tests' programs stay in bin/ beside the
# DLL; a tool that links the library gets it copied beside it.
if(WIN32 AND BUILD_SHARED_LIBS)
  add_custom_command(
    TARGET doctor
    POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:ConfigForge::configforge>
            $<TARGET_FILE_DIR:doctor>
    VERBATIM)
endif()
# An installed shared build finds the library by its run path.
if(BUILD_SHARED_LIBS AND NOT WIN32)
  if(APPLE)
    set(doctor_rpath "@loader_path/../${CMAKE_INSTALL_LIBDIR}")
  else()
    set(doctor_rpath "$ORIGIN/../${CMAKE_INSTALL_LIBDIR}")
  endif()
  set_target_properties(doctor PROPERTIES INSTALL_RPATH "${doctor_rpath}")
endif()

# Everything clang-tidy checks, less cert-err33-c: it asks that the
# result of every fprintf to stderr be checked, and a diagnostic that
# could not be printed has nowhere better to be reported.
if(CMAKE_C_CLANG_TIDY)
  set(doctor_tidy ${CMAKE_C_CLANG_TIDY} --checks=-cert-err33-c)
  set_target_properties(doctor PROPERTIES C_CLANG_TIDY "${doctor_tidy}")
endif()
