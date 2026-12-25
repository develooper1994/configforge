# ConfigForge as an ESP-IDF component (M-28). The options are the ones at
# the top of configforge/configforge.h; a project changes one for itself and
# the component alike with
#   idf_build_set_property(COMPILE_DEFINITIONS "CF_WITH_TOML=1" APPEND)
# before project().
idf_component_register(SRCS "configforge.c" INCLUDE_DIRS ".")
