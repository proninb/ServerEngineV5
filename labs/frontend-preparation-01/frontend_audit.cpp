// Measure the same output contract with three frontend preparation strategies.
#include "contextual_pp.hpp"
#include "frontend_preparation.hpp"
#include <iostream>
#include <iomanip>
using namespace v5::pp;
constexpr const char* prelude_name="__v5_project_predefines__.h";
void add_blob(Store& s,std::string name,std::string data){
    for(const auto& f:s.files)if(f.path==name)throw v5::pp::Error("duplicate synthetic prelude path");
    Blob b;b.raw=std::move(data);lex(b);auto id=narrow(s.blobs.size());s.blobs.push_back(std::move(b));s.files.push_back({std::move(name),id});
}
std::vector<std::string> roots_for(const std::string& path,bool prelude){
    if(prelude)return {prelude_name,path};
    return {path};
}
std::string spelling(const Result& r){std::string out;r.output.visit([&](Ref ref){if(!out.empty())out+=' ';out+=r.text(ref);});return out;}
void require(bool ok,const char* msg){if(!ok)throw v5::pp::Error(msg);}
void self_test(const fs::path& dir){
    fs::create_directories(dir);auto write=[&](const char* name,const std::string& data){std::ofstream f(dir/name,std::ios::binary|std::ios::trunc);if(!f)throw std::runtime_error("fixture write failed");f<<data;if(!f)throw std::runtime_error("fixture write failed");};
    write("base.h","#pragma once\nint common;\n");
    write("a.page","#define T int\n#include <base.h>\nT a;\nBASE v;\n");
    write("b.page","#ifdef T\n#error leaked\n#endif\n#define T double\n#include \"base.h\"\nT b;\nBASE w;\n");
    write("bad.h","/* unclosed\n");
    write("bad2.h","\"unclosed\n");
    // Explicitly remove only our reserved missing fixture name.
    fs::remove(dir/"__missing_frontend_fixture__.h");
    std::vector<Entry> entries={{'H',"base.h"},{'S',"a.page"},{'S',"b.page"},{'H',"base.h"}};
    auto baseline=acquire(dir,entries,false,1);unsigned checks=0;
    auto test=[&](bool ok,const char* msg){require(ok,msg);++checks;};
    for(unsigned workers:{1u,2u,4u,8u,16u}){
        auto actual=acquire_read_lex(dir,entries,workers);
        test(equivalent(baseline,actual),"raw token equivalence");
        test(v5::source::digest(baseline)==v5::source::digest(actual),"raw digest mismatch");
        add_blob(actual,prelude_name,"#define BASE float\n");const FileCatalogIndex catalog(actual);
        test(catalog.size()==4,"catalog size or prelude registration");
        for(bool compact:{false,true}){
            auto run=[&](const char* name){return Processor(catalog,compact,{},ContextPolicy::serverengine).run(roots_for(name,true));};
            auto a=run("a.page");auto b=run("b.page");
            auto old=Processor(actual,compact,{},ContextPolicy::serverengine).run(roots_for("a.page",true));
            test(a.digest()==old.digest(),"shared index provenance");
            test(spelling(a)=="int common ; int a ; float v ;","first root");
            test(spelling(b)=="int common ; double b ; float w ;","macro or once state leaked");
            test(run("a.page").digest()==a.digest(),"repeat root digest");
        }
    }
    auto error=[&](bool pipeline,const std::vector<Entry>& list,unsigned workers){try{if(pipeline)(void)acquire_read_lex(dir,list,workers);else(void)acquire(dir,list,false,workers);}catch(const std::exception& e){return std::string(e.what());}return std::string{};};
    for(auto list:{std::vector<Entry>{{'H',"bad.h"},{'H',"bad2.h"}},std::vector<Entry>{{'H',"bad.h"},{'H',"__missing_frontend_fixture__.h"}},std::vector<Entry>{{'H',"../bad.h"},{'H',"bad.h"}}}){
        auto expected=error(false,list,1);test(!expected.empty(),"expected acquisition error");
        for(unsigned workers:{1u,4u,8u})test(error(true,list,workers)==expected,"diagnostic order changed");
    }
    // Duplicate catalog paths are rejected even for a manually built Store.
    Store invalid;add_blob(invalid,"a.h","int a;\n");invalid.files.push_back(invalid.files.front());bool rejected=false;
    try{(void)FileCatalogIndex(invalid);}catch(const v5::pp::Error&){rejected=true;}test(rejected,"duplicate catalog accepted");
    std::cout<<"FRONTEND_PREPARATION_CONTRACT_PASS "<<checks<<" checks\n";
}
struct Stats {
    u64 occurrences=0,events=0,expansions=0,traces=0,synthetic=0,tokens=0,records=0,bytes=0,peak=0,steps=0;
    double setup=0,pp=0,verify=0;Digest digest;
};
int main(int argc,char** argv){try{
    if(argc==3&&std::string_view(argv[1])=="--self-test"){self_test(argv[2]);return 0;}
    if(argc!=7)throw v5::pp::Error("usage: frontend_audit rounds workers root catalog entries predefines");
    int rounds=std::stoi(argv[1]);auto workers=static_cast<unsigned>(std::stoul(argv[2]));
    require(rounds>=1&&rounds<=30&&workers>=1&&workers<=64,"invalid rounds/workers");
    auto input=manifest(argv[4]);auto entries=manifest(argv[5]);auto prelude=read_file(argv[6]);const bool has_prelude=!prelude.empty();
    std::vector<u64> reference(entries.size());u64 raw_reference=0;bool reference_set=false;
    const char* names[]={"baseline","shared","pipeline"};
    for(int round=0;round<=rounds;++round)for(int position=0;position<3;++position){
        int arm=(round+position)%3;ReadLexMetrics work;auto start=Clock::now();
        // Every sample acquires fresh bytes/tokens. No incremental build or cache reuse.
        auto s=arm==2?acquire_read_lex(argv[3],input,workers,&work):acquire(argv[3],input,false,workers);
        if(has_prelude)add_blob(s,prelude_name,prelude);
        double acquire_ms=elapsed(start);
        start=Clock::now();auto raw_digest=v5::source::digest(s);double raw_verify_ms=elapsed(start);
        if(reference_set&&raw_digest!=raw_reference)throw v5::pp::Error("raw source/token digest mismatch");
        if(!reference_set)raw_reference=raw_digest;
        start=Clock::now();std::optional<FileCatalogIndex> index;if(arm)index.emplace(s);double index_ms=arm?elapsed(start):0;
        Stats x;u64 catalog_builds=arm?1:0;
        for(std::size_t i=0;i<entries.size();++i){auto& e=entries[i];try{
            start=Clock::now();auto processor=arm?Processor(*index,true,{},ContextPolicy::serverengine):Processor(s,true,{},ContextPolicy::serverengine);
            if(!arm)++catalog_builds;
            x.setup+=elapsed(start);
            start=Clock::now();auto r=processor.run(roots_for(e.path,has_prelude));x.pp+=elapsed(start);
            start=Clock::now();auto d=r.digest();if(!reference_set)reference[i]=d;else if(d!=reference[i])throw v5::pp::Error("independent root digest mismatch");
            x.digest.byte(static_cast<unsigned char>(e.role));x.digest.text(e.path);x.digest.word(d);x.verify+=elapsed(start);
            x.occurrences+=r.occurrences.size();x.events+=r.events.size();x.expansions+=r.expansions;x.traces+=r.traces.size();x.synthetic+=r.synthetic.size();
            x.tokens+=r.output.count;x.records+=r.output.runs.size();x.bytes+=r.output.bytes();x.peak=std::max(x.peak,r.bytes());x.steps+=r.steps;
        }catch(const std::exception& err){throw v5::pp::Error("root "+std::to_string(i+1)+"/"+std::to_string(entries.size())+" ["+e.role+"] "+e.path+": "+err.what());}}
        reference_set=true;
        std::cout<<std::setprecision(12)<<"{\"arm\":\""<<names[arm]<<"\",\"round\":"<<round
        <<",\"acquire_ms\":"<<acquire_ms<<",\"index_ms\":"<<index_ms<<",\"root_setup_ms\":"<<x.setup<<",\"setup_ms\":"<<(index_ms+x.setup)<<",\"pp_ms\":"<<x.pp
        <<",\"total_ms\":"<<(acquire_ms+index_ms+x.setup+x.pp)<<",\"verify_ms\":"<<x.verify<<",\"raw_verify_ms\":"<<raw_verify_ms
        <<",\"catalog_builds\":"<<catalog_builds<<",\"catalog_insertions\":"<<catalog_builds*s.files.size()
        <<",\"pipeline_worker_wall_ms\":"<<work.worker_wall_ms<<",\"pipeline_registration_ms\":"<<work.registration_ms<<",\"pipeline_read_work_ms\":"<<work.read_work_ms<<",\"pipeline_lex_work_ms\":"<<work.lex_work_ms
        <<",\"files\":"<<s.files.size()<<",\"roots\":"<<entries.size()<<",\"raw_tokens\":"<<s.token_count()<<",\"raw_storage_bytes\":"<<s.payload_bytes()
        <<",\"occurrences\":"<<x.occurrences<<",\"events\":"<<x.events<<",\"expansions\":"<<x.expansions<<",\"traces\":"<<x.traces
        <<",\"synthetic\":"<<x.synthetic<<",\"output_tokens\":"<<x.tokens<<",\"output_records\":"<<x.records<<",\"sum_root_output_bytes\":"<<x.bytes
        <<",\"peak_root_retained_bytes\":"<<x.peak<<",\"steps\":"<<x.steps<<",\"digest\":\""<<std::hex<<x.digest.value<<"\",\"raw_digest\":\""<<raw_digest<<std::dec<<"\",\"equivalent\":true}\n"<<std::flush;
    }
    return 0;
}catch(const std::exception& e){std::cerr<<"FRONTEND_PREPARATION_FAILED "<<e.what()<<'\n';return 1;}}
