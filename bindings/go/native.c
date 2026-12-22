/* The library, one translation unit: native/ is the amalgamation that
   go generate writes (D-171). When it is missing, run go generate. */
#include "native_stamp.h" /* its digest, so that Go sees a new one */
#include "native/configforge.c"

/* Go strings already hold the argument bytes supplied by the caller. */
cf_builder* cfgo_app_utf8(const char* name, int argc, char** argv, char** environment) {
    return app_builder_inputs(name, argc, argv, environment, CF_FALSE);
}
