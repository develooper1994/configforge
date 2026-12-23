/* Pinned rival benchmark wrapper. Valid strict object corpus only.
 * Reads from disk inside timed process; emits one status line per file. */
#include <cstdio>
#include <cstdlib>
#include <cstring>
#if defined(YY)
#include "yyjson.h"
#elif defined(SIMD)
#include "simdjson.h"
#else
#include "rapidjson/reader.h"
#include "rapidjson/memorystream.h"
#endif
int main(int argc, char** argv) {
#if defined(SIMD)
    simdjson::dom::parser parser;
#elif !defined(YY)
    rapidjson::Reader reader;
#endif
    if (argc < 3 || std::strcmp(argv[1],"check")!=0) return 2;
    for (int i=2;i<argc;++i) {
        FILE* f=std::fopen(argv[i],"rb");
        if (!f) return 2;
        if (std::fseek(f,0,SEEK_END)) return 2;
        long amount=std::ftell(f);
        if (amount<0 || std::fseek(f,0,SEEK_SET)) return 2;
        size_t n=static_cast<size_t>(amount);
#if defined(SIMD)
        size_t pad=simdjson::SIMDJSON_PADDING;
#else
        size_t pad=0;
#endif
        char* bytes=static_cast<char*>(std::malloc(n+pad+1));
        if (!bytes) return 2;
        size_t got=std::fread(bytes,1,n,f);
        std::fclose(f);
        if (got!=n) { std::free(bytes); return 2; }
        std::memset(bytes+n,0,pad+1);
        size_t first=0;
        while (first<n && (bytes[first]==' '||bytes[first]=='\r'||bytes[first]=='\n'||bytes[first]=='\t')) ++first;
        bool ok=(first<n&&bytes[first]=='{');
#if defined(YY)
        yyjson_doc* doc=yyjson_read_opts(bytes,n,YYJSON_READ_NOFLAG,nullptr,nullptr);
        ok=ok&&doc!=nullptr;
        if (doc) yyjson_doc_free(doc);
#elif defined(SIMD)
        simdjson::dom::element value;
        auto error=parser.parse(bytes,n,false).get(value);
        ok=ok&&error==simdjson::SUCCESS;
#else
        rapidjson::MemoryStream stream(bytes,n);
        rapidjson::BaseReaderHandler<rapidjson::UTF8<>> events;
        const auto result=reader.Parse<rapidjson::kParseValidateEncodingFlag|rapidjson::kParseFullPrecisionFlag>(stream,events);
        ok=ok&&static_cast<bool>(result);
#endif
        std::free(bytes);
        if (!ok) return 1;
        std::printf("%s: ok\n",argv[i]);
    }
    return 0;
}
