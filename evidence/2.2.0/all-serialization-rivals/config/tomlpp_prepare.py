from pathlib import Path
s=Path('bench.c').read_text()
s=s.replace('static int cmp(','''int bench_append(void *o,const char *k,size_t kn,const char *v,size_t vn) {
    return append(o,(str){k,kn},(str){v,vn});
}
extern int rival_tomlpp(const char*,size_t,void*);
static int cpp_parse(const char *p,size_t n,out *o) { return rival_tomlpp(p,n,o); }
static int cmp(''')
s=s.replace('} else if (ok && o->mode == 1) {','} else if (ok && o->mode == 1) {\n        if(o->used)qsort(o->data,o->used,sizeof(row),cmp);')
s=s.replace('          emit(o,(str){r.toptab.u.tab.key[i]','          append(o,(str){r.toptab.u.tab.key[i]')
s=s.replace('    if (!parse)\n','    if (!strcmp(argv[1],"tomlpp") && !strcmp(format,"toml") && !strcmp(argv[2],"dom"))parse=cpp_parse;\n    if (!parse)\n')
assert 'parse=cpp_parse' in s
assert 'if(o->used)qsort' in s
assert 'append(o,(str){r.toptab' in s
Path('tomlpp_bench.c').write_text(s)
