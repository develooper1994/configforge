
cf_bool bench_cbor_direct(void*, const char*, size_t, const cf_value*);
cf_bool bench_cbor_typed(void*, const char*, size_t, cf_i64);
/* Benchmark-only hooks. Not an API or a proposed code path. */
__attribute__((noinline,noclone))
cf_bool bench_cbor_direct(void* ctx, const char* name, size_t n, const cf_value* v) {
    return cbor_enc_scalar(ctx, name, n, v, CF_FALSE, NULL);
}
__attribute__((noinline,noclone))
cf_bool bench_cbor_typed(void* ctx, const char* name, size_t n, cf_i64 v) {
    cbor_enc* e = (cbor_enc*)ctx;
    cbor_put_text(e->out, name, n, CF_FALSE);
    cbor_put_int(e->out, v);
    return CF_TRUE;
}
