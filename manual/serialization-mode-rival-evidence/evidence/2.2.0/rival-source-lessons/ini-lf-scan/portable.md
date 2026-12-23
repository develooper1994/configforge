# INI LF-only reader: ARM32 and big-endian validation

Unmodified dev baseline 88700234b13c5d80abc89c1ab931030d6a70a269 and the exact private INI scan experiment from [the native report](README.md), built from C with standalone CMake Release, CF_FORCE_PORTABLE and CF_SINGLE_THREADED, optional YAML/XML off. Zig 0.15.2 static musl; QEMU user 10.0.13 from the same previously verified Debian archive (SHA-256 ca6ede739327a20ae5a3498230c8a3a9a072c586e131bc6bcc1201eb1725e336). Emulation is correctness evidence only.

Each binary emitted a complete transcript of 1,296 inert cases (nine heads, eight tails, eighteen lengths). Included LF, CR, CRLF, EOF, trailing section garbage, unterminated headers, comments, spaces, arrays and reopened arrays; actual sink events, values, line/column, error code/reason and normalized unknown offset. All four transcripts are 227260 bytes and byte-identical; normalized SHA-256 6b1a21e0227577087f0615bcddeaaa36ccf3e7b48b1cbb0644658a96670420d4. Exact baseline/candidate SDK tests: 4/4 on ARM32 LE, 4/4 on PowerPC64 BE. No performance claim from emulation and no product change in this evidence commit.

## Reproduction harness

```c
#include "configforge/cf_serialize.h"
#include <stdio.h>
#include <string.h>
static void bytes(const char *p,size_t n){
    size_t i;
    if(p==NULL){fputs("-",stdout);return;}
    for(i=0;i<n;i++)printf("%02x",(unsigned int)(unsigned char)p[i]);
}
static cf_bool table(void *ctx,const char *p,size_t n){
    (void)ctx;fputs("T ",stdout);bytes(p,n);puts("");return CF_TRUE;
}
static cf_bool arr(void *ctx,const char *p,size_t n){
    (void)ctx;fputs("A ",stdout);bytes(p,n);puts("");return CF_TRUE;
}
static cf_bool scalar(void *ctx,const char *p,size_t n,const cf_value *v,cf_bool t,const cf_loc *loc){
    (void)ctx;printf("S %u %u %d %d ",loc->line,loc->col,(int)t,(int)v->type);
    bytes(p,n);fputs(" = ",stdout);
    if(v->type==CF_TYPE_TEXT)bytes(v->u.t.p,v->u.t.n);
    puts("");return CF_TRUE;
}
static cf_bool close_node(void *ctx){(void)ctx;puts("E");return CF_TRUE;}
int main(void){
    static const char *prefix[]={"item = ","; comment ","# comment ","[sec]# tail ","[broken ","foo[] = ","\titem \t= \r ","broken assignment ","="};
    static const char *tail[]={"","\n","\r\n","\r","\rX","\n[sec] unexpected","\nitem =   ","\r\nfoo[] = x\nbar = a\nfoo[] = y"};
    static const size_t lens[]={0,1,2,7,8,15,16,31,32,63,64,65,127,128,129,511,512,777};
    char doc[1024];
    const cf_codec *c=cf_codec_by_name("ini");
    unsigned int a,b,j,seen=0;
    if(c==NULL) return 2;
    for(a=0;a<sizeof prefix/sizeof prefix[0];a++)for(b=0;b<sizeof tail/sizeof tail[0];b++)for(j=0;j<sizeof lens/sizeof lens[0];j++){
        cf_error er=CF_ERROR_INIT;
        cf_blob in;
        cf_doc_sink s;
        size_t n=strlen(prefix[a]),q=strlen(tail[b]),k;
        cf_bool ok;
        memcpy(doc,prefix[a],n);
        for(k=0;k<lens[j];k++)doc[n+k]=(k%17==0)?' ':((k%19==0)?'\r':(char)('a'+(k%25)));
        n+=lens[j];memcpy(doc+n,tail[b],q);n+=q;
        memset(&s,0,sizeof s);s.size=sizeof s;s.begin_table=table;s.begin_array=arr;s.scalar=scalar;s.end=close_node;
        cf_blob_mem(&in,doc,n,"test.ini");printf("case %u\n",++seen);
        ok=cf_codec_decode(c,&in,&s,&er);
        if(!ok) {
            unsigned long off=er.offset==(size_t)-1?0u:(unsigned long)er.offset+1u;
            printf("R 0 %d %d %u %u %lu ",er.code,er.reason,er.where.line,er.where.col,off);
            bytes(er.message,strlen(er.message));puts("");
        } else puts("R 1");
    }
    printf("total %u\n",seen);return 0;
}
```

## Build and transcript replay

```bash
#!/bin/bash
set -eu
D="$(pwd)"
export PYTHONPATH="$D/tools" PATH="$D/tools/bin:$PATH"
export ZIG_GLOBAL_CACHE_DIR="$D/zig-global" ZIG_LOCAL_CACHE_DIR="$D/zig-local"
arch="$1"; target="$2"
cat > "cc-$arch" <<EOT
#!/bin/sh
exec "$D/tools/ziglang/zig" cc -target "$target" -static "\$@"
EOT
chmod +x "cc-$arch"
for x in base candidate; do
  b="sdk-$arch-$x"; log="build-$arch-$x.log"
  cmake -G Ninja -S "$x/lib/serialize" -B "$b" -DCMAKE_BUILD_TYPE=Release -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_C_COMPILER="$D/cc-$arch" -DCMAKE_CROSSCOMPILING_EMULATOR="$D/emulator/usr/bin/qemu-$arch" -DCF_FORCE_PORTABLE=ON -DCF_SINGLE_THREADED=ON -DCF_WITH_XML=OFF -DCF_WITH_YAML=OFF -DBUILD_TESTING=ON -DCF_BUILD_TESTING=ON >"$log" 2>&1
  cmake --build "$b" --parallel 2 >>"$log" 2>&1
  ctest --test-dir "$b" --output-on-failure >>"$log" 2>&1
  inc=$(find "$x/lib" -type d -name include -printf '-I%p ')
  "./cc-$arch" -std=c89 -O2 $inc -I"$b/generated" transcript.c "$b/libconfigforge_serialize.a" -lm -o "transcript-$arch-$x"
  "$D/emulator/usr/bin/qemu-$arch" "./transcript-$arch-$x" > "transcript-$arch-$x.log"
done
cmp "transcript-$arch-base.log" "transcript-$arch-candidate.log"
readelf -h "transcript-$arch-candidate"|grep -E 'Machine:|Data:'
grep -H 'tests passed' build-$arch-*.log
tail -1 "transcript-$arch-candidate.log"
sha256sum "transcript-$arch-candidate.log"
```

```text
  Data:                              2's complement, little endian
  Machine:                           ARM
build-arm-base.log:100% tests passed out of 4
build-arm-candidate.log:100% tests passed out of 4
total 1296
6b1a21e0227577087f0615bcddeaaa36ccf3e7b48b1cbb0644658a96670420d4  transcript-arm-candidate.log
  Data:                              2's complement, big endian
  Machine:                           PowerPC64
build-ppc64-base.log:100% tests passed out of 4
build-ppc64-candidate.log:100% tests passed out of 4
total 1296
6b1a21e0227577087f0615bcddeaaa36ccf3e7b48b1cbb0644658a96670420d4  transcript-ppc64-candidate.log
```
