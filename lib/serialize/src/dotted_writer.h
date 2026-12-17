#ifndef CF_DOTTED_WRITER_H
#define CF_DOTTED_WRITER_H

#include "configforge/cf_build_options.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"

#include <string.h>

#if CF_WITH_EMIT && (CF_WITH_INI || CF_WITH_TOML)

/* Append an already formatted name to a section path. Reserve the same
   two spare bytes that both writers use; the caller owns its grammar
   and when a new section is emitted. */
CF_INLINE cf_bool cfi_dotted_writer_append(char* path, size_t cap, size_t* len,
                                           const char* name, size_t n) {
    if (*len + n + 2 > cap) {
        return CF_FALSE;
    }
    if (*len > 0) {
        path[(*len)++] = '.';
    }
    memcpy(path + *len, name, n);
    *len += n;
    return CF_TRUE;
}

/* The two formats share single-bracket output for an already
   formatted section name, not the decision to open a section. */
CF_INLINE void cfi_dotted_writer_header(cf_sink* out, const char* path, size_t n,
                                        cf_bool compact) {
    cf_sink_puts(out, compact ? "[" : "\n[");
    cf_sink_write(out, path, n);
    cf_sink_puts(out, "]\n");
}

/* Write the key and separator with one capacity check when both fit.
   Preserve the sink's forward copy for keys aliasing the output and
   defer clipping/counting to the normal sink for short/null buffers. */
CF_INLINE void cfi_dotted_writer_name_eq(cf_sink* out, const char* name, size_t n,
                                         cf_bool compact, cf_bool fuse) {
    const char* eq = compact ? "=" : " = ";
    size_t      m  = compact ? 1u : 3u;

    if (fuse && out->buf != NULL && out->len < out->cap) {
        size_t left = out->cap - out->len;
        if (n < left && m < left - n) {
            char*  dst = out->buf + out->len;
            size_t i;
            for (i = 0; i < n; ++i) {
                dst[i] = name[i];
            }
            memcpy(dst + n, eq, m);
            out->len += n + m;
            return;
        }
    }
    cf_sink_write(out, name, n);
    cf_sink_puts(out, eq);
}

#endif
#endif
