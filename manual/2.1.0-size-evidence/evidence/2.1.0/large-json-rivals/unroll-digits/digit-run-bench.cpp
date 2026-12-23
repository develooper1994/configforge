#include <chrono>
#include <cstdio>
#include <cstdint>
#include <fstream>
#include <string>
#include <vector>
extern "C" uint64_t trial_digit_run(const char*,size_t,size_t);
struct Run { std::string text; size_t before; };
int main(int argc,char **argv) {
    if (argc!=3) return 2;
    std::ifstream f(argv[1]); if(!f) return 2;
    std::vector<Run> runs;
    Run r;
    while(f >> r.before >> r.text) runs.push_back(r);
    if(runs.empty()) return 2;
    auto n=std::stoul(argv[2]);
    auto start=std::chrono::steady_clock::now();
    uint64_t h=0;
    for(size_t j=0;j<(n?n:1);++j) {
        for(auto const& a:runs) {
            const auto got=trial_digit_run(a.text.data(),a.text.size(),a.before);
            if(!n) std::printf("%016llx\n",static_cast<unsigned long long>(got));
            h+=got;
        }
    }
    auto ns=std::chrono::duration<double,std::nano>(std::chrono::steady_clock::now()-start).count();
    if(n) std::printf("%.6f %016llx\n",ns/n/runs.size(),static_cast<unsigned long long>(h));
}
