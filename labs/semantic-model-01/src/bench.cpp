#include "fixture.hpp"
#include <chrono>
#include <iostream>
#include <random>
#include <iomanip>
using namespace v5lab;
using Clock=std::chrono::steady_clock;
double ms(Clock::time_point t){return std::chrono::duration<double,std::milli>(Clock::now()-t).count();}
std::uint64_t mix(std::uint64_t h,id v){return (h^v)*1099511628211ull;}
std::uint64_t add(std::uint64_t h,Link l){for(id x:{l.source.object,l.source.path,l.target.object,l.target.path,l.file})h=mix(h,x);return h;}
struct Result{std::uint64_t scan{},random{},query{},lookup{};std::size_t count{};bool operator==(const Result&)const=default;};
template<class M>Result measure(const Prepared& p,std::string_view kind,std::string_view arm,int round,double prep,auto create){
    auto t=Clock::now();M model=create();double build=ms(t);Result r;r.count=model.size();
    t=Clock::now();r.scan=14695981039346656037ull;model.visit([&](id w,Link l){r.scan=add(mix(r.scan,w),l);});double scan=ms(t);
    std::mt19937 rng(42);std::vector<id> positions; if(model.size()){positions.reserve(100000);for(int i=0;i<100000;++i)positions.push_back(id(rng()%model.size()+1));}
    t=Clock::now();r.random=1;for(auto w:positions)r.random=add(r.random,model.at(w));double random=ms(t);
    t=Clock::now();Index idx(model);double index=ms(t);
    t=Clock::now();r.query=1;for(id o=1;o<=model.objects.size();++o){r.query=mix(r.query,o);for(auto w:idx.object(o))r.query=mix(r.query,w);}for(id f=1;f<=model.files;++f){r.query=mix(r.query,f);for(auto w:idx.file(f))r.query=mix(r.query,w);}double query=ms(t);
    t=Clock::now();r.lookup=1;for(id o=1;o<=model.objects.size()&&o<=128;++o)for(auto w:idx.object(o))r.lookup=add(mix(r.lookup,w),model.at(w));if(model.files)for(auto w:idx.file(1))r.lookup=add(mix(r.lookup,w),model.at(w));double lookup=ms(t);
    std::size_t groups=0,recipes=0,skips=0,dense=0;if constexpr(std::is_same_v<M,Structural>){groups=model.runs.size();recipes=model.recipes.size();skips=model.skips.size();dense=model.dense.size();}else dense=model.links.size();
    std::cout<<std::setprecision(12)<<"{\"case\":\""<<kind<<"\",\"arm\":\""<<arm<<"\",\"round\":"<<round<<",\"objects\":"<<p.in.objects.size()<<",\"types\":"<<p.in.types.size()<<",\"input_rules\":"<<p.in.rules.size()<<",\"explicit\":"<<p.in.explicit_links.size()<<",\"links\":"<<r.count<<",\"prep_ms\":"<<prep<<",\"build_ms\":"<<build<<",\"scan_ms\":"<<scan<<",\"random_ms\":"<<random<<",\"index_ms\":"<<index<<",\"query_ms\":"<<query<<",\"lookup_ms\":"<<lookup<<",\"model_bytes\":"<<model.storage()<<",\"relation_bytes\":"<<model.relation_bytes()<<",\"index_bytes\":"<<idx.storage()<<",\"groups\":"<<groups<<",\"extra_recipes\":"<<recipes<<",\"skips\":"<<skips<<",\"dense\":"<<dense<<",\"scan_digest\":\""<<r.scan<<"\",\"random_digest\":\""<<r.random<<"\",\"query_digest\":\""<<r.query<<"\",\"lookup_digest\":\""<<r.lookup<<"\"}\n"<<std::flush;
    return r;
}
int main(int argc,char** argv){try{int rounds=argc>1?std::stoi(argv[1]):5;bool large=argc>2&&std::string_view(argv[2])=="large";require(rounds>=1&&rounds<=30,"rounds 1..30");for(auto kind:{"unique","repeated","mixed","exceptions"}){
    id n=large?30000:6000,w=large?400:64; // 12M or 384K logical defaults; same dimensions across arms.
    Input in=fixture(kind,n,w); auto t=Clock::now();Prepared p(in);double prep=ms(t);Result oracle{};bool have=false;
    for(int round=0;round<=rounds;++round)for(int i=0;i<3;++i){int arm=(i+round)%3;Result r;
        if(arm==0)r=measure<Dense>(p,kind,"dense",round,prep,[&]{return Dense(p);});
        else if(arm==1)r=measure<Structural>(p,kind,"exact",round,prep,[&]{return Structural(p,Structural::Mode::exact);});
        else r=measure<Structural>(p,kind,"declarative",round,prep,[&]{return Structural(p,Structural::Mode::declarative);});
        if(!have){oracle=r;have=true;}else require(r==oracle,"logical oracle mismatch");
    }
}return 0;}catch(const std::exception& e){std::cerr<<"BENCH_FAILED "<<e.what()<<'\n';return 1;}}
