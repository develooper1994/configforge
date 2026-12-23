#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#if defined(YY)
#include "yyjson.h"
#elif defined(SIMD)
#include "simdjson.h"
#else
#include "rapidjson/reader.h"
#include "rapidjson/memorystream.h"
#endif
struct Receipt{
    uint64_t bits=0,count=0;
    bool full=false;
    void take(double d){
        uint64_t q;
        std::memcpy(&q,&d,8);
        bits+=q; ++count;
        if(full)std::printf("%016llx\n",static_cast<unsigned long long>(q));
    }
};
#if !defined(YY) && !defined(SIMD)
struct Receiver : rapidjson::BaseReaderHandler<rapidjson::UTF8<>,Receiver> {
    Receipt* receipt;
    bool Double(double d){receipt->take(d);return true;}
    bool Int(int){return false;}
    bool Uint(unsigned){return false;}
    bool Int64(int64_t){return false;}
    bool Uint64(uint64_t){return false;}
};
#endif
int main(int argc,char** argv){
    if(argc!=4||std::strcmp(argv[1],"checked")!=0)return 2;
    std::ifstream file(argv[2],std::ios::binary);
    if(!file)return 2;
    std::string bytes((std::istreambuf_iterator<char>(file)),std::istreambuf_iterator<char>());
    size_t rawsize=bytes.size();
    unsigned loops=static_cast<unsigned>(std::stoul(argv[3]));
    Receipt rec;rec.full=loops==0;
#if defined(SIMD)
    bytes.resize(rawsize+simdjson::SIMDJSON_PADDING+1u);
    simdjson::dom::parser parser;
#elif !defined(YY)
    rapidjson::Reader reader;
    Receiver h;h.receipt=&rec;
#endif
    auto begin=std::chrono::steady_clock::now();
    for(unsigned i=0;i<(loops?loops:1);++i){
#if defined(YY)
        yyjson_doc* doc=yyjson_read_opts(bytes.data(),rawsize,YYJSON_READ_NOFLAG,nullptr,nullptr);
        if(!doc)return 3;
        yyjson_val* arr=yyjson_obj_get(yyjson_doc_get_root(doc),"quotes");
        if(!yyjson_is_arr(arr)){yyjson_doc_free(doc);return 3;}
        size_t ix,mx;yyjson_val* v;
        yyjson_arr_foreach(arr,ix,mx,v){
            if(!yyjson_is_real(v)){yyjson_doc_free(doc);return 3;}
            rec.take(yyjson_get_real(v));
        }
        yyjson_doc_free(doc);
#elif defined(SIMD)
        simdjson::dom::element doc;
        simdjson::dom::array arr;
        if(parser.parse(bytes.data(),rawsize,false).get(doc)||doc["quotes"].get(arr))return 3;
        for(auto v:arr){
            double real;
            if(v.get_double().get(real))return 3;
            rec.take(real);
        }
#else
        rapidjson::MemoryStream stream(bytes.data(),rawsize);
        if(!reader.Parse<rapidjson::kParseValidateEncodingFlag|rapidjson::kParseFullPrecisionFlag>(stream,h))return 3;
#endif
    }
    auto end=std::chrono::steady_clock::now();
    if(loops)std::printf("%.8f %llu %016llx\n",
        std::chrono::duration<double,std::milli>(end-begin).count()/loops,
        static_cast<unsigned long long>(rec.count),
        static_cast<unsigned long long>(rec.bits));
    return 0;
}
