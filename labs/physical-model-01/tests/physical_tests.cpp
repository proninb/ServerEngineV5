#include "physical.hpp"
#include <iostream>
#include <fstream>
#include <filesystem>
using namespace v5physical;
unsigned positive=0,negative=0;
void rejected(auto fn){bool fail=false;try{fn();}catch(const std::invalid_argument&){fail=true;}require(fail,"invalid artifact accepted");++negative;}
void reseal(Words& b){b.back()=hash(std::span<const word>(b).first(b.size()-1));}
void check(const Input& in,id width){Layout l(narrow(in.objects.size()),width);Prepared p(in);Structural m(p,Structural::Mode::declarative);auto expected=oracle(p,l);for(auto mode:{Mode::dense,Mode::structural,Mode::image,Mode::sparse}){auto plan=compile(m,l,mode==Mode::dense?Mode::dense:Mode::structural);if(mode==Mode::image||mode==Mode::sparse)plan=image_from(plan,l,mode);auto b=encode(plan,l);auto view=open(b,l);Words actual(l.total);execute(view,l,actual);require(actual==expected,"fixture mismatch");++positive;
    auto broken=b;broken.pop_back();rejected([&]{(void)open(broken,l);});broken=b;broken[0]^=1;rejected([&]{(void)open(broken,l);});rejected([&]{(void)open(b,l,generation+1);});broken=b;broken[9]=UINT64_MAX;reseal(broken);rejected([&]{(void)open(broken,l);});broken=b;broken.back()^=1;rejected([&]{(void)open(broken,l);});
    if(mode==Mode::dense&&!plan.direct.empty()){broken=b;broken[header]=pack(l.total,l.total);reseal(broken);rejected([&]{(void)open(broken,l);});}
    if(mode==Mode::structural&&!plan.domains.empty()){broken=b;auto at=header+plan.direct.size()+plan.recipes.size();broken[at]=pack(l.total,0);reseal(broken);rejected([&]{(void)open(broken,l);});}
    if(mode==Mode::sparse&&!plan.intervals.empty()){broken=b;auto at=header+plan.images.size();broken[at]=pack(l.total,1);reseal(broken);rejected([&]{(void)open(broken,l);});}
    // Re-read a real serialized file in a fresh buffer without compiler input.
    if(in.objects.size()==2){const auto file=std::filesystem::path("physical-lab-test.bin");{std::ofstream out(file,std::ios::binary|std::ios::trunc);out.write(reinterpret_cast<const char*>(b.data()),static_cast<std::streamsize>(b.size()*sizeof(word)));require(bool(out),"file write");}Words read(b.size());{std::ifstream f(file,std::ios::binary);f.read(reinterpret_cast<char*>(read.data()),static_cast<std::streamsize>(read.size()*sizeof(word)));require(bool(f),"file read");}std::filesystem::remove(file);require(read==b,"file roundtrip");Words fresh(l.total);execute(open(read,l),l,fresh);require(fresh==expected,"file state");++positive;}
}}
int main(){try{for(auto kind:{"unique","repeated","mixed","exceptions"})for(id n:{1u,2u,17u,128u})for(id w:{1u,7u,64u})check(fixture(kind,n,w),w);
    // Empty rules, no links; default values and untouched reference slots.
    Input empty;empty.files=1;empty.types={{1,0,0}};empty.objects={{2,1},{3,1}};check(empty,4);
    // Fully overridden shared type; all default links suppressed, explicit cross-object links only.
    Input all;all.files=1;all.types={{1,0,1}};all.rules={{0,1,1,1}};all.objects={{2,1},{3,1}};all.explicit_links={{{2,2},{1,1},1},{{1,2},{2,1},1}};check(all,4);
    std::cout<<"PHYSICAL_MODEL_TEST_PASS positive="<<positive<<" negative="<<negative<<'\n';return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
