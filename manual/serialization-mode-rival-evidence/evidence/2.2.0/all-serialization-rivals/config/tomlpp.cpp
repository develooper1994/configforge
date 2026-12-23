#include <toml++/toml.hpp>
extern "C" int bench_append(void*,const char*,size_t,const char*,size_t);
extern "C" int rival_tomlpp(const char *p,size_t n,void *o) {
  try {
    auto table=toml::parse(std::string_view(p,n));
    for (auto&& [key, node]: table) {
      const auto* value=node.as_string();
      if(!value || !bench_append(o,key.data(),key.length(),value->get().data(),value->get().size()))return 0;
    }
    return 1;
  } catch(const toml::parse_error&) {return 0;}
}
