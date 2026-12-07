#include "oracle.hpp"
#include <iostream>
#include <iomanip>
using namespace v5abi;
using Clock=std::chrono::steady_clock;
double ms(Clock::time_point t){return std::chrono::duration<double,std::milli>(Clock::now()-t).count();}
int main(int argc,char** argv){try{
    if(argc>1&&std::string_view(argv[1])=="--child")return child_main(argc,argv);
    int rounds=argc>1?std::stoi(argv[1]):5;bool large=argc>2&&std::string_view(argv[2])=="large";require(rounds>=1&&rounds<=30,"rounds");
    for(auto kind:{"unique","repeated","mixed","exceptions"}){
        id n=large?30000:6000,w=large?400:64;Input in=fixture(kind,n,w);auto t=Clock::now();Prepared p(in);double prep=ms(t);t=Clock::now();Structural m(p,Structural::Mode::declarative);double semantic=ms(t);word logical_digest=scan_digest(m);
        auto expected_layout=large?native_probe<402>(n):native_probe<66>(n);auto expected=large?oracle<402>(in,expected_layout):oracle<66>(in,expected_layout);word expected_digest=state_hash(expected);
        for(int round=0;round<=rounds;++round)for(int j=0;j<3;++j){int arm=(j+round)%3;const char* name=std::array{"dense_lazy","structural_lazy","structural_eager"}[arm];bool shared=arm!=0,eager=arm==2;
            t=Clock::now();Layout l(n,w);double abi=ms(t);double compile_time,encode_time;word recipes;Words b;
            {t=Clock::now();auto plan=compile(m,l,shared);compile_time=ms(t);recipes=plan.direct.size()+plan.recipes.size();t=Clock::now();b=encode(plan,l);encode_time=ms(t);}
            t=Clock::now();auto view=open(b,l);double validate=ms(t);auto map_name=unique_name();Mapping mapping;word faults0=fault_count();t=Clock::now();mapping.attach(map_name,l.total,true);double map=ms(t);word faults1=fault_count();auto mem=mapping.bytes();t=Clock::now();if(eager)std::memset(mem.data(),0,mem.size());double zero=ms(t);word faults2=fault_count();t=Clock::now();execute(view,l,mem);double materialize=ms(t);word faults3=fault_count();require(faults0<=faults1&&faults1<=faults2&&faults2<=faults3,"page-fault counter wrap");
            require(std::equal(mem.begin(),mem.end(),expected.begin(),expected.end()),"full initial byte state mismatch");word digest=state_hash(mem);require(digest==expected_digest,"state digest mismatch");t=Clock::now();external_roundtrip(argv[0],map_name,l,mem);double child=ms(t);require(get(mem,l.chain)==get(expected,l.chain),"parent state changed");t=Clock::now();mapping.reset();double unload=ms(t);
            std::cout<<std::setprecision(12)<<"{\"case\":\""<<kind<<"\",\"arm\":\""<<name<<"\",\"round\":"<<round<<",\"objects\":"<<n<<",\"links\":"<<m.size()<<",\"prep_ms\":"<<prep<<",\"semantic_ms\":"<<semantic<<",\"abi_ms\":"<<abi<<",\"compile_ms\":"<<compile_time<<",\"encode_ms\":"<<encode_time<<",\"validate_ms\":"<<validate<<",\"map_ms\":"<<map<<",\"zero_ms\":"<<zero<<",\"materialize_ms\":"<<materialize<<",\"map_faults\":"<<faults1-faults0<<",\"zero_faults\":"<<faults2-faults1<<",\"materialize_faults\":"<<faults3-faults2<<",\"child_ms\":"<<child<<",\"unload_ms\":"<<unload<<",\"artifact_bytes\":"<<b.size()*8<<",\"memory_bytes\":"<<l.total<<",\"stride\":"<<l.stride<<",\"compiled_recipes\":"<<recipes<<",\"scan_digest\":\""<<logical_digest<<"\",\"state_digest\":\""<<digest<<"\",\"external_pass\":true}\n"<<std::flush;
        }
    }return 0;
}catch(const std::exception& e){std::cerr<<"ABI_SHM_FAILED "<<e.what()<<'\n';return 1;}}
