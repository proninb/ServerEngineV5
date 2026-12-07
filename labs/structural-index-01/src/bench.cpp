#include "fixture.hpp"
#include "index.hpp"
#include <chrono>
#include <iostream>
#include <random>
#include <iomanip>
using namespace v5index;
using Clock=std::chrono::steady_clock;
double ms(Clock::time_point t){return std::chrono::duration<double,std::milli>(Clock::now()-t).count();}
std::uint64_t mix(std::uint64_t h,id v){return (h^v)*1099511628211ull;}
std::uint64_t add(std::uint64_t h,Link l){for(id x:{l.source.object,l.source.path,l.target.object,l.target.path,l.file})h=mix(h,x);return h;}
struct Result{std::uint64_t query{},lookup{},sample{};std::size_t incidences{},contributions{};bool operator==(const Result&)const=default;};
template<class I>Result measure(const Structural& m,std::string_view kind,std::string_view arm,int round,double build,double prep,std::uint64_t scan,std::uint64_t random){
    auto t=Clock::now();I idx(m);double index=ms(t);Result r;r.query=1;
    t=Clock::now();for(id o=1;o<=m.objects.size();++o){r.query=mix(r.query,o);idx.object(o,[&](id w){r.query=mix(r.query,w);++r.incidences;});}double object_ms=ms(t);
    t=Clock::now();for(id f=1;f<=m.files;++f){r.query=mix(r.query,f);idx.file(f,[&](id w){r.query=mix(r.query,w);++r.contributions;});}double file_ms=ms(t);
    t=Clock::now();r.lookup=1;for(id o=1;o<=m.objects.size()&&o<=128;++o)idx.object(o,[&](id w){r.lookup=add(mix(r.lookup,w),m.at(w));});if(m.files)idx.file(1,[&](id w){r.lookup=add(mix(r.lookup,w),m.at(w));});double lookup=ms(t);
    // Selective GET_LINK-style lookup including empty/small and hotspot objects.
    std::mt19937 rng(108);std::vector<id> probes;for(unsigned j=0;j<2048;++j)probes.push_back(static_cast<id>(rng()%m.objects.size()+1));
    t=Clock::now();r.sample=1;for(auto o:probes){r.sample=mix(r.sample,o);idx.object(o,[&](id w){r.sample=add(mix(r.sample,w),m.at(w));});}double sample=ms(t);
    std::cout<<std::setprecision(12)<<"{\"case\":\""<<kind<<"\",\"arm\":\""<<arm<<"\",\"round\":"<<round<<",\"objects\":"<<m.objects.size()<<",\"types\":"<<m.types.size()<<",\"links\":"<<m.size()<<",\"prep_ms\":"<<prep<<",\"build_ms\":"<<build<<",\"index_ms\":"<<index<<",\"object_ms\":"<<object_ms<<",\"file_ms\":"<<file_ms<<",\"query_ms\":"<<object_ms+file_ms<<",\"lookup_ms\":"<<lookup<<",\"sample_ms\":"<<sample<<",\"model_bytes\":"<<m.storage()<<",\"index_bytes\":"<<idx.storage()<<",\"direct_runs\":"<<idx.direct_runs()<<",\"fallback_runs\":"<<idx.fallback_runs()<<",\"incidences\":"<<r.incidences<<",\"contributions\":"<<r.contributions<<",\"scan_digest\":\""<<scan<<"\",\"random_digest\":\""<<random<<"\",\"query_digest\":\""<<r.query<<"\",\"lookup_digest\":\""<<r.lookup<<"\",\"sample_digest\":\""<<r.sample<<"\"}\n"<<std::flush;
    return r;
}
int main(int argc,char** argv){try{int rounds=argc>1?std::stoi(argv[1]):5;bool large=argc>2&&std::string_view(argv[2])=="large";require(rounds>=1&&rounds<=30,"rounds 1..30");for(auto kind:{"unique","repeated","mixed","exceptions"}){
    Input in=fixture(kind,large?30000:6000,large?400:64);auto t=Clock::now();Prepared p(in);double prep=ms(t);Result oracle{};bool have=false;
    // Rebuild one identical declarative model per arm; rotate order and charge
    // all index preparation, including selector compilation. No warm cache reuse.
    for(int round=0;round<=rounds;++round)for(int i=0;i<3;++i){int arm=(i+round)%3;t=Clock::now();Structural m(p,Structural::Mode::declarative);double build=ms(t);
        std::uint64_t scan=14695981039346656037ull,random=1;m.visit([&](id w,Link l){scan=add(mix(scan,w),l);});std::mt19937 rng(42);for(int j=0;j<100000;++j)random=add(random,m.at(static_cast<id>(rng()%m.size()+1)));
        Result r;if(arm==0)r=measure<Csr>(m,kind,"csr",round,build,prep,scan,random);else if(arm==1)r=measure<RangeIndex>(m,kind,"range",round,build,prep,scan,random);else r=measure<RuleIndex>(m,kind,"rule",round,build,prep,scan,random);
        if(!have){oracle=r;have=true;}else require(oracle==r,"query oracle mismatch");
    }
}return 0;}catch(const std::exception& e){std::cerr<<"BENCH_FAILED "<<e.what()<<'\n';return 1;}}
