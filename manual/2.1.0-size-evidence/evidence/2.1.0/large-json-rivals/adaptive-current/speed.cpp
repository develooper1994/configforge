#include <chrono>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>
#include <cstdio>
#if defined(CF)
#include "configforge/cf_numeric.h"
#elif defined(YY)
#include "yyjson.h"
#elif defined(SIMD) || defined(SIMD_SWAR) || defined(SIMD_BOUNDED)
#include "simdjson.h"
#elif defined(RAPID)
#include "rapidjson/reader.h"
#include "rapidjson/memorystream.h"
struct Result : rapidjson::BaseReaderHandler<rapidjson::UTF8<>, Result> {
  double x=0;
  bool Double(double y) { x=y; return true; }
  bool Int(int y) { x=y; return true; }
  bool Uint(unsigned y) { x=y; return true; }
  bool Uint64(uint64_t y) { x=static_cast<double>(y); return true; }
  bool Int64(int64_t y) { x=static_cast<double>(y); return true; }
};
#endif

#ifdef COUNT_SIMD_TEST
unsigned long long simd_digit_hits=0;
#endif
__attribute__((noinline)) static bool read_number(const std::string& s, size_t len, double& x) {
#if defined(CF)
  return cf_text_to_f64(s.data(), len, &x, nullptr)!=0;
#elif defined(YY)
  yyjson_val v;
  const char* e=yyjson_read_number(s.c_str(),&v,0,nullptr,nullptr);
  if(e!=s.c_str()+len) return false;
  x=yyjson_get_num(&v);
  return true;
#elif defined(SIMD) || defined(SIMD_SWAR) || defined(SIMD_BOUNDED)
  const auto* p=reinterpret_cast<const uint8_t*>(s.data());
# if defined(SIMD_SWAR)
  return simdjson::fallback::numberparsing::parse_double(p).get(x)==simdjson::SUCCESS;
# elif defined(SIMD_BOUNDED)
  return simdjson::haswell::numberparsing::parse_double(p,p+len).get(x)==simdjson::SUCCESS;
# else
  (void)len;
  return simdjson::haswell::numberparsing::parse_double(p).get(x)==simdjson::SUCCESS;
# endif
#elif defined(RAPID)
  rapidjson::MemoryStream st(s.data(),len);
  rapidjson::Reader r;
  Result result;
  if(!r.Parse<rapidjson::kParseFullPrecisionFlag>(st,result)||st.Tell()!=len) return false;
  x=result.x;
  return true;
#endif
}
int main(int argc,char** argv) {
  if(argc!=3) return 2;
  std::ifstream f(argv[1]);
  if(!f) return 3;
  std::vector<std::pair<std::string, size_t>> tokens;
  std::string s;
  while(std::getline(f,s)) {
    auto len=s.size();
    s.append(64, ' ');
    tokens.emplace_back(s,len);
  }
  if(tokens.empty()) return 4;
  unsigned repeats=static_cast<unsigned>(std::stoul(argv[2]));
  uint64_t sum=0;
  unsigned rejected=0;
  const auto start=std::chrono::steady_clock::now();
  for(unsigned r=0;r<(repeats?repeats:1);++r)
    for(const auto& v:tokens) {
      uint64_t bits=0;
      double x=0.0;
      const bool ok=read_number(v.first,v.second,x);
      if(ok) std::memcpy(&bits,&x,sizeof(bits));
      else ++rejected;
      if(!repeats) std::printf("%d %016llx\n",int(ok),static_cast<unsigned long long>(bits));
      sum+=bits;
    }
  const auto end=std::chrono::steady_clock::now();
  if(repeats) std::printf("%.6f %016llx %u\n",
    std::chrono::duration<double,std::nano>(end-start).count()/(double(tokens.size())*repeats),
    static_cast<unsigned long long>(sum),rejected);
#ifdef COUNT_SIMD_TEST
  std::fprintf(stderr, "digit8_hits=%llu\n",simd_digit_hits);
#endif
  return 0;
}
