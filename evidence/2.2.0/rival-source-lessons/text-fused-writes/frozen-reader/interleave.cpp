#define main unused_reader_main
#include "reader-common.cpp"
#undef main
#include <random>
#include <array>

int main(int argc,char** argv){
    if(argc!=4)return 2;
    std::ifstream in(argv[1],std::ios::binary);
    if(!in)return 2;
    const std::string input{std::istreambuf_iterator<char>(in),{}};
    const unsigned reps=static_cast<unsigned>(std::strtoul(argv[2],nullptr,10));
    std::mt19937 rng(static_cast<unsigned>(std::strtoul(argv[3],nullptr,10)));
    if(setenv("CF_INI_PROBE","original",1)!=0)return 2;
    const cf_codec a=*cf_codec_by_name("ini");
    if(setenv("CF_INI_PROBE","fused",1)!=0)return 2;
    const cf_codec b=*cf_codec_by_name("ini");
    if(a.decode!=b.decode||a.encoder==b.encoder)return 2;
    Context ctx(32u*1024u*1024u);
    auto once=[&](const cf_codec* c){
       ctx.rows.clear();ctx.used=0;cf_read(ctx,c,input);std::sort(ctx.rows.begin(),ctx.rows.end());
    };
    cf_codec slot=a;
    once(&slot);
    const Rows expected=ctx.rows;
    slot.encoder=b.encoder;
    once(&slot);if(ctx.rows!=expected)return 2;
    for(unsigned trial=0;trial<25;trial++){
       std::array<unsigned,3> lanes{{0,1,2}};
       std::shuffle(lanes.begin(),lanes.end(),rng);
       uint64_t times[3]{};
       for(unsigned l:lanes){
          slot.encoder=l==2?b.encoder:a.encoder;
          uint64_t t=ns(CLOCK_THREAD_CPUTIME_ID);
          for(unsigned i=0;i<reps;i++)once(&slot);
          times[l]=ns(CLOCK_THREAD_CPUTIME_ID)-t;
          if(ctx.rows!=expected)return 2;
       }
       std::printf("%u,%llu,%llu,%llu,%u,%u,%u\n",trial,(unsigned long long)times[0],(unsigned long long)times[1],(unsigned long long)times[2],lanes[0],lanes[1],lanes[2]);
    }
    return 0;
}
