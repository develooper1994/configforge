/*
 * xmldiff.c - the same bytes to ConfigForge's XML reader and to libxml2's
 * SAX2 parser, in one process (K-4d).
 *
 * Well-formedness only: the reader sits on expat, so a comparison of values
 * would be expat's against libxml2's events, and what differs there is this
 * reader's own rules (D-23's key mapping), which its tests hold. Each side
 * answers accept or refuse; both refusing is agreement. ConfigForge refuses
 * more than ill-formed text (a DOCTYPE, a namespace prefix, mixed content,
 * an attribute and a child of one name, siblings of one name apart, a
 * value at the root: lib/serialize/src/xml.c:3-24), so the sides are
 *
 *   lib-refuses   libxml2 refuses, ConfigForge reads
 *   cf-refuses    ConfigForge refuses, libxml2 reads
 *
 * and a difference that no rule of xmldiff.known covers aborts, so
 * libFuzzer keeps the input. The key of a rule is a part of the message of
 * the side that refuses. libxml2 loads nothing: XML_PARSE_NONET and
 * XML_PARSE_NO_XXE, no DTD loading, no entity substitution. The rule file
 * is diff_known.c's. C89, public headers only (libxml2's are C99-safe).
 */

#undef CF_INTERNAL_API
#define CF_INTERNAL_API 0

#include "configforge/cf_alloc.h"
#include "configforge/cf_error.h"
#include "configforge/cf_serialize.h"
#include "configforge/cf_value.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <libxml/parser.h>

#include "diff_known.h"

#ifndef XD_KNOWN
#error "XD_KNOWN names the file of documented differences"
#endif

int LLVMFuzzerTestOneInput(const unsigned char* data, size_t size);

enum { XD_INPUT_MAX = 8192 };

enum { XD_LIB_REFUSES, XD_CF_REFUSES, XD_SIDES };

static const char* const g_sides[XD_SIDES] = {"lib-refuses", "cf-refuses"};

static dk_known g_known;

/* ------------------------------------------------------------------ *
 * ConfigForge's side: the codec's events, taken and dropped
 * ------------------------------------------------------------------ */

static cf_bool xd_cf_open(void* ctx, const char* name, size_t n) {
    (void)ctx;
    (void)name;
    (void)n;
    return CF_TRUE;
}

static cf_bool xd_cf_scalar(void* ctx, const char* name, size_t n, const cf_value* v,
                            cf_bool textual, const cf_loc* at) {
    (void)ctx;
    (void)name;
    (void)n;
    (void)v;
    (void)textual;
    (void)at;
    return CF_TRUE;
}

static cf_bool xd_cf_end(void* ctx) {
    (void)ctx;
    return CF_TRUE;
}

static char* xd_cf_text(void* ctx, size_t n) {
    return (char*)cf_arena_alloc((cf_arena*)ctx, n);
}

static void* xd_cf_work(void* ctx, size_t n) {
    return cf_arena_alloc((cf_arena*)ctx, n);
}

static cf_bool xd_run_cf(const cf_blob* in, cf_error* err) {
    cf_doc_sink     sink;
    cf_bool         ok;
    cf_arena*       ar    = cf_arena_new(NULL, 0);
    const cf_codec* codec = cf_codec_by_name("xml");

    if (ar == NULL || codec == NULL) {
        cf_arena_free(ar);
        fprintf(stderr, "xmldiff: no arena or no xml codec\n");
        abort();
    }
    memset(&sink, 0, sizeof sink);
    sink.size         = sizeof sink;
    sink.begin_table  = xd_cf_open;
    sink.begin_array  = xd_cf_open;
    sink.scalar       = xd_cf_scalar;
    sink.end          = xd_cf_end;
    sink.ctx          = ar;
    sink.reserve_text = xd_cf_text;
    sink.reserve_work = xd_cf_work;
    ok                = cf_codec_decode(codec, in, &sink, err);
    cf_arena_free(ar);
    return ok;
}

/* ------------------------------------------------------------------ *
 * libxml2's side: SAX2, every event dropped
 * ------------------------------------------------------------------ */

static void xd_lib_silent(void* ctx, const char* fmt, ...) {
    (void)ctx;
    (void)fmt;
}

static void xd_lib_structured(void* ctx, const xmlError* e) {
    (void)ctx;
    (void)e;
}

/* Reads `in` through libxml2's SAX2 parser; on a refusal, its message in
   `msg`. */
static cf_bool xd_run_lib(const cf_blob* in, char* msg, size_t room) {
    xmlSAXHandler   sax;
    xmlParserCtxt*  ctxt;
    const xmlError* e;
    cf_bool         ok;

    msg[0] = '\0';
    memset(&sax, 0, sizeof sax);
    sax.initialized = XML_SAX2_MAGIC;
    ctxt            = xmlNewSAXParserCtxt(&sax, NULL);
    if (ctxt == NULL) {
        fprintf(stderr, "xmldiff: libxml2 has no parser context\n");
        abort();
    }
    xmlCtxtSetErrorHandler(ctxt, xd_lib_structured, NULL);
    (void)xd_lib_silent;
    (void)xmlCtxtReadMemory(ctxt, in->p, (int)in->n, NULL, NULL,
                            XML_PARSE_NONET | XML_PARSE_NO_XXE | XML_PARSE_NOERROR |
                                XML_PARSE_NOWARNING);
    ok = (cf_bool)(ctxt->wellFormed && ctxt->errNo == 0);
    if (!ok) {
        e = xmlCtxtGetLastError(ctxt);
        sprintf(msg, "%.*s (code %d)", (int)(room - 32u),
                (e != NULL && e->message != NULL) ? e->message : "?", ctxt->errNo);
    }
    xmlFreeParserCtxt(ctxt);
    return ok;
}

/* ------------------------------------------------------------------ *
 * The comparison
 * ------------------------------------------------------------------ */

static void xd_report(const char* side, const unsigned char* d, size_t n, cf_bool a_ok,
                      const char* am, cf_bool b_ok, const char* bm) {
    size_t i;

    fprintf(stderr, "xmldiff: undocumented difference, side %s\n", side);
    fprintf(stderr, "  configforge: %s%s\n",
            a_ok ? "accepts" : "refuses: ", a_ok ? "" : am);
    fprintf(stderr, "  libxml2:     %s%s\n",
            b_ok ? "accepts" : "refuses: ", b_ok ? "" : bm);
    fprintf(stderr, "  input (%lu bytes, hex):", (unsigned long)n);
    for (i = 0; i < n; ++i) {
        fprintf(stderr, "%s%02x", (i % 32u == 0) ? "\n   " : " ", (unsigned)d[i]);
    }
    fprintf(stderr, "\n");
}

/* Whether the names of the XML 1.0 edition that expat follows, the fourth, are all that
   it refuses. The fifth, libxml2's, allows nearly every character past ASCII in a name.
   Each such character at which expat stops, "not well-formed (invalid token)", gets an
   ASCII letter in its place; the document has then to be read, or to be refused for a
   reason that is documented. `d` is changed. */
static cf_bool xd_edition(unsigned char* d, size_t n) {
    char         want[64];
    unsigned int round;

    for (round = 0; round < 64u; ++round) {
        cf_error     err = CF_ERROR_INIT;
        cf_blob      blob;
        cf_bool      ok;
        size_t       at;
        size_t       len;
        unsigned int line = 1;
        unsigned int col  = 1;

        blob.p    = (const char*)d;
        blob.n    = n;
        blob.name = "fuzz.xml";
        ok        = xd_run_cf(&blob, &err);
        if (ok) {
            return CF_TRUE;
        }
        if (strstr(err.message, "not well-formed (invalid token)") == NULL) {
            ok = dk_covered(&g_known, XD_CF_REFUSES, d, n, err.message);
            cf_error_clear(&err);
            return ok;
        }
        /* The byte of the line and the column that the message says. */
        for (at = 0; at < n; ++at) {
            sprintf(want, "fuzz.xml:%u:%u:", line, col);
            if (d[at] >= 0xC2u && strncmp(err.message, want, strlen(want)) == 0) {
                break;
            }
            if ((d[at] & 0xC0u) != 0x80u) {
                ++col; /* a column is a character */
            }
            if (d[at] == '\n') {
                ++line;
                col = 1;
            }
        }
        cf_error_clear(&err);
        if (at == n) {
            return CF_FALSE;
        }
        len = (d[at] >= 0xF0u) ? 4u : ((d[at] >= 0xE0u) ? 3u : 2u);
        if (len > n - at) {
            return CF_FALSE;
        }
        memset(d + at, 'a', len);
    }
    return CF_FALSE;
}

int LLVMFuzzerTestOneInput(const unsigned char* data, size_t size) {
    static unsigned char in[XD_INPUT_MAX];
    static unsigned char edited[XD_INPUT_MAX];
    static char          bm[CF_MESSAGE_MAX + 64];
    static int           started;
    cf_error             ae = CF_ERROR_INIT;
    cf_blob              blob;
    cf_bool              a_ok;
    cf_bool              b_ok;
    int                  side = -1;

    if (!g_known.loaded) {
        dk_load(&g_known, "xmldiff", XD_KNOWN, g_sides, XD_SIDES, -1, NULL);
    }
    if (!started) {
        xmlInitParser();
        started = 1;
    }
    if (size > sizeof in) {
        size = sizeof in;
    }
    if (size > 0) {
        memcpy(in, data, size);
    }
    blob.p    = (const char*)in;
    blob.n    = size;
    blob.name = "fuzz.xml";
    a_ok      = xd_run_cf(&blob, &ae);
    b_ok      = xd_run_lib(&blob, bm, sizeof bm);
    if (a_ok && !b_ok) {
        side = XD_LIB_REFUSES;
    } else if (!a_ok && b_ok) {
        side = XD_CF_REFUSES;
    }
    if (side >= 0 &&
        !dk_covered(&g_known, side, in, size,
                    (side == XD_LIB_REFUSES) ? bm : ae.message) &&
        !(side == XD_CF_REFUSES && memcpy(edited, in, size) != NULL &&
          xd_edition(edited, size))) {
        xd_report(g_sides[side], in, size, a_ok, ae.message, b_ok, bm);
        abort();
    }
    return 0;
}
