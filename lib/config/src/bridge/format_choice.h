/* Private format selection shared by configuration file bridges. */
#ifndef CONFIGFORGE_BRIDGE_FORMAT_CHOICE_H
#define CONFIGFORGE_BRIDGE_FORMAT_CHOICE_H

#include "configforge/cf_serialize.h"

CF_INLINE const char* cfi_bridge_format(const char* explicit_format, const char* path) {
    if (explicit_format != NULL) {
        return explicit_format;
    }
    return (path != NULL) ? cf_format_of_path(path) : NULL;
}

/* A registered codec shadows built-ins. A non-NULL format never falls
 * back to the extension; the caller owns content fallback and errors. */
CF_INLINE const cf_codec* cfi_bridge_codec(const cf_codec* const* own, size_t n,
                                           const char* format, const char* path) {
    const cf_codec* codec = cf_codec_among(own, n, format, path);
    if (codec != NULL) {
        return codec;
    }
    return (format != NULL) ? cf_codec_by_name(format) : cf_codec_by_path(path);
}

#endif
