/*
 * diagnostics.h - the list of what is wrong with files, for `gen check --all`
 * and `gen build --json` (D-209).
 */

#ifndef CONFIGFORGE_GEN_DIAGNOSTICS_H
#define CONFIGFORGE_GEN_DIAGNOSTICS_H

#include <configforge/configforge.h>

struct gen_diagnostic;

/* All zero but `arena`, which keeps the texts. */
typedef struct gen_diagnostics {
    cf_arena*              arena;
    struct gen_diagnostic* first;
    struct gen_diagnostic* last;
    size_t                 errors;
    size_t                 warnings;
    cf_bool                unusable; /* an input could not be read */
    cf_bool                lost;     /* no room for one */
} gen_diagnostics;

/* Every error and warning of `b` goes to `d`. */
cf_bool gen_diagnostics_ask(gen_diagnostics* d, cf_builder* b);
/* The handler that does it, and an error of the tool's own. */
void gen_diagnostics_take(const cf_error* e, int severity, void* user);
void gen_diagnostics_say(gen_diagnostics* d, cf_code code, const char* key,
                         const char* message);
/* The list on stdout, a line each or as JSON; the exit code it means. */
int gen_diagnostics_print(const gen_diagnostics* d, cf_bool json);

#endif /* CONFIGFORGE_GEN_DIAGNOSTICS_H */
