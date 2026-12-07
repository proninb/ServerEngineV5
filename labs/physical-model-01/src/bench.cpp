#include "physical.hpp"
#include <chrono>
#include <iostream>
#include <iomanip>
using namespace v5physical;
using Clock=std::chrono::steady_clock;
double ms(Clock::time_point t){return std::chrono::duration<double,std::milli>(Clock::now()-t).count();}
word scan(const Structural& m){word h=14695981039346656037ull;m.visit([&](id w,Link x){for(id a:{w,x.source.object,x.source.path,x.target.object,x.target.path,x.file})h=(h^a)*1099511628211ull;});return h;}
int main(int argc,char** argv){try{
    int rounds=argc>1?std::stoi(argv[1]):5;bool large=argc>2&&std::string_view(argv[2])=="large";require(rounds>=1&&rounds<=30,"rounds");
    for(auto kind:{"unique","repeated","mixed","exceptions"}){
        id n=large?30000:6000,w=large?400:64;Layout l(n,w);Input in=fixture(kind,n,w);auto t=Clock::now();Prepared p(in);double prep=ms(t);t=Clock::now();Structural m(p,Structural::Mode::declarative);double semantic=ms(t);auto logical_digest=scan(m);auto expected=oracle(p,l);word expected_digest=hash(expected);
        for(int round=0;round<=rounds;++round)for(int j=0;j<4;++j){int arm=(j+round)%4;Mode mode=static_cast<Mode>(arm+1);auto name=std::array{"dense","structural","image","sparse"}[arm];
            double compile_ms=0,encode_ms=0;word recipes=0;Words b;
            {t=Clock::now();Plan plan=compile(m,l,mode==Mode::dense?Mode::dense:Mode::structural);if(mode==Mode::image||mode==Mode::sparse)plan=image_from(plan,l,mode);compile_ms=ms(t);recipes=plan.compiled_recipes;t=Clock::now();b=encode(plan,l);encode_ms=ms(t);}
            // No model dependency in LOAD. Fresh destination; validate before writing.
            t=Clock::now();auto v=open(b,l);double validate=ms(t);t=Clock::now();Words mem(l.total);double zero=ms(t);t=Clock::now();execute(v,l,mem);double materialize=ms(t);
            require(mem==expected,"full initial state mismatch");word digest=hash(mem);require(digest==expected_digest,"state digest mismatch");
            std::cout<<std::setprecision(12)<<"{\"case\":\""<<kind<<"\",\"arm\":\""<<name<<"\",\"round\":"<<round<<",\"objects\":"<<n<<",\"links\":"<<m.size()<<",\"prep_ms\":"<<prep<<",\"semantic_ms\":"<<semantic<<",\"compile_ms\":"<<compile_ms<<",\"encode_ms\":"<<encode_ms<<",\"validate_ms\":"<<validate<<",\"zero_ms\":"<<zero<<",\"materialize_ms\":"<<materialize<<",\"artifact_bytes\":"<<b.size()*sizeof(word)<<",\"memory_bytes\":"<<mem.size()*sizeof(word)<<",\"compiled_recipes\":"<<recipes<<",\"scan_digest\":\""<<logical_digest<<"\",\"state_digest\":\""<<digest<<"\"}\n"<<std::flush;
        }
    }return 0;
}catch(const std::exception& e){std::cerr<<"BENCH_FAILED "<<e.what()<<'\n';return 1;}}
