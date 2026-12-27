/*
 * csv_internal.h - what csv.c, csv_emit.c and dom.c share. Private to
 * lib/serialize/src: not CF_API, not installed, not a promise. C89.
 */

#ifndef CONFIGFORGE_CSV_INTERNAL_H
#define CONFIGFORGE_CSV_INTERNAL_H

#include "configforge/cf_build_options.h"
#include "configforge/cf_port.h"
#include "configforge/cf_serialize.h"

/* The one key of the document: the list of its records. */
#define CSV_ROWS "rows"

#if CF_WITH_CSV && CF_WITH_EMIT

/* Where the writer is in the document. */
typedef enum csv_at {
    CSV_AT_START = 0,
    CSV_AT_ROWS,    /* in the document's table */
    CSV_AT_NAMES,   /* in the list, before the columns' names */
    CSV_AT_NAME,    /* among the names */
    CSV_AT_RECORDS, /* in the list, behind them */
    CSV_AT_FIELD,   /* in a record */
    CSV_AT_END      /* behind the list */
} csv_at;

typedef struct csv_enc {
    cf_encoder_head head; /* first, as every encoder's */
    cf_sink*        out;
    size_t          cols;
    size_t          col; /* of the record */
    csv_at          at;
    char            sep;
} csv_enc;

typedef char csv_enc_fits[(sizeof(csv_enc) <= CF_ENCODER_STATE_MAX) ? 1 : -1];

/* The encoders of cf_codec_csv and cf_codec_tsv: csv_emit.c. */
cf_bool cfi_csv_encoder(cf_sink* out, void* state, cf_doc_sink* sink);
cf_bool cfi_tsv_encoder(cf_sink* out, void* state, cf_doc_sink* sink);

#endif

#endif
