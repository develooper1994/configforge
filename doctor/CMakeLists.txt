# Doctor reads reports; the library produces them. Keeping them apart is
# what stops the tool from growing a resolver of its own, so the rules
# are a library of their own (cf_doctor.h), not a feature of the
# configuration library: a device that reads configuration does not
# carry the rules that audit it. Static, so there is one ABI to keep,
# the configuration library's. The program (tools/doctor) is the library
# with a command line around it.
# It sees the configuration library's internal tier (D-51, D-88): it is a part
# of the SDK, and the programs over it are not (D-345). Not under lib/, which is
# what a device carries and what the amalgamation, the MISRA gate and the
# mutation runs are about.
add_definitions(-DCF_INTERNAL_API=1)
add_library(configforge_doctor STATIC src/engine.c src/gate.c)
add_library(ConfigForge::configforge_doctor ALIAS configforge_doctor)
target_link_libraries(configforge_doctor PUBLIC configforge)
target_include_directories(
  configforge_doctor
  PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)
set_target_properties(
  configforge_doctor
  PROPERTIES C_STANDARD 90
             C_STANDARD_REQUIRED ON
             C_EXTENSIONS OFF
             POSITION_INDEPENDENT_CODE ON)
configforge_apply_warnings(configforge_doctor)
configforge_apply_hardening(configforge_doctor)
configforge_apply_analysis(configforge_doctor)

if(CMAKE_C_CLANG_TIDY)
  set(doctor_tidy ${CMAKE_C_CLANG_TIDY} --checks=-cert-err33-c)
  set_target_properties(configforge_doctor PROPERTIES C_CLANG_TIDY
                                                      "${doctor_tidy}")
endif()
