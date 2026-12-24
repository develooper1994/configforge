#ifndef CF_HYBRID_PILOT_H
#define CF_HYBRID_PILOT_H
#include "configforge/cf_serialize.h"
enum hy_field { HY_PORT, HY_WORKERS, HY_TIMEOUT, HY_COUNT };
enum hy_status { HY_MISSING, HY_WRONG_TYPE, HY_INT, HY_STALE };
typedef struct hy_entry {
    int type;
    cf_i64 value;
} hy_entry;
typedef struct hy_index {
    unsigned long generation;
    cf_bool valid;
    hy_entry entries[HY_COUNT];
} hy_index;
cf_bool hy_refresh(hy_index*, unsigned long, const cf_blob*, cf_error*);
enum hy_status hy_lookup(const hy_index*, unsigned long, unsigned int, cf_i64*);
#endif
