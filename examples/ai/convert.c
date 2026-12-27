/* Convert a document from one format to another: no contract, no layers. */
#include <configforge/cf_dom.h>

#include <stdio.h>
#include <string.h>

int main(void) {
    static const char toml[] = "name = \"api\"\nport = 8000\nids = [1, 2]\n";
    static char       out[1024];
    cf_error          err = CF_ERROR_INIT;
    cf_blob           in;
    cf_sink           sink;
    cf_dom*           dom;
    cf_bool           ok;

    /* start:1 */
    cf_blob_mem(&in, toml, strlen(toml), "inline.toml");
    dom = cf_dom_read(cf_codec_by_name("toml"), &in, NULL, &err);
    if (dom == NULL) {
        fprintf(stderr, "%s\n", err.message);
        return 1;
    }
    cf_sink_init(&sink, out, sizeof out);
    ok = cf_dom_write(dom, cf_codec_by_name("json"), &sink, &err);
    cf_dom_free(dom);
    if (!ok || cf_sink_overflowed(&sink)) {
        fprintf(stderr, "%s\n", ok ? "out is too small" : err.message);
        return 1;
    }
    cf_sink_terminate(&sink);
    /* end:1 */
    fputs(out, stdout);
    return 0;
}
