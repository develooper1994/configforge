#include <configforge/configforge.h>

static union {
    cf_i64 align;
    char bytes[16384];
} storage;

volatile int result;
volatile size_t arena_used;

static int probe(const char *bytes, size_t len, const char *format) {
    cf_error err = CF_ERROR_INIT;
    cf_arena *arena = cf_arena_fixed(storage.bytes, sizeof storage.bytes);
    cf_builder *b = cf_build_in(arena);
    cf_config *cfg;
    int value;
    if (b == NULL || !cf_builder_document(b, "firmware", CF_RANK_SYS_FILE,
                                           bytes, len, format, 0)) {
        return -1;
    }
    cfg = cf_builder_create(b, &err);
    if (cfg == NULL) {
        return -2;
    }
    value = (int)cf_get_int(cfg, "server.port", -3);
    arena_used = cf_arena_used(arena);
    cf_config_free(cfg);
    cf_arena_wipe(arena);
    return value;
}

int main(void) {
    static const char json[] = "{\"server\":{\"port\":443}}";
    result = probe(json, sizeof json - 1, "json");
#if PROBE_TOML
    if (result == 443) {
        static const char toml[] = "[server]\nport=443\n";
        result = probe(toml, sizeof toml - 1, "toml");
    }
#endif
    return result != 443;
}
