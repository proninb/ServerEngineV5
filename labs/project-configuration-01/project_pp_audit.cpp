// Independent-root audit with explicit ServerEngine macro policy.
#include "contextual_pp.hpp"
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
void builtin_contract(){
    Store s;
    add_blob(s,"base.h",R"PP(#ifdef _MSC_VER
#pragma warning(push)
#endif
#ifdef __cplusplus
#error native branch must not run
#endif
#ifndef __cplusplus
semantic_only
#endif
#if defined(__cplusplus) || defined(_MSC_VER)
#error host macro leaked
#else
project_context
#endif
)PP");
    add_blob(s,"native.h","#define __cplusplus 202002\n#ifdef __cplusplus\nnative_enabled\n#endif\n#undef __cplusplus\n#ifndef __cplusplus\nundefined_again\n#endif\n");
    add_blob(s,"unknown.h","#ifdef __has_include\n#endif\n");
    add_blob(s,"value.h","#if __cplusplus\n#endif\n");
    for(bool compact:{false,true}){
        auto a=Processor(s,compact,{},ContextPolicy::serverengine).run({"base.h"});
        require(spelling(a)=="semantic_only project_context","unexpected host macro");
        auto b=Processor(s,compact,{},ContextPolicy::serverengine).run({"native.h"});
        require(spelling(b)=="native_enabled undefined_again","configured definedness failed");
        auto c=Processor(s,compact,{},ContextPolicy::serverengine).run({"base.h"});
        require(a.digest()==c.digest(),"macro state leaked");
        for(const auto* name:{"unknown.h","value.h"}){
            bool rejected=false;try{(void)Processor(s,compact,{},ContextPolicy::serverengine).run({name});}catch(const v5::pp::Error&){rejected=true;}
            require(rejected,"unsupported builtin accepted");
        }
        bool rejected=false;try{(void)Processor(s,compact).run({"base.h"});}catch(const v5::pp::Error&){rejected=true;}
        require(rejected,"strict mode changed");
    }
    auto a=Processor(s,false,{},ContextPolicy::serverengine).run({"base.h"});
    auto b=Processor(s,true,{},ContextPolicy::serverengine).run({"base.h"});
    require(a.digest()==b.digest(),"builtin branch provenance mismatch");
    std::cout<<"SERVERENGINE_BUILTIN_POLICY_PASS 13 checks\n";
}
void include_policy_contract(){
    Store s;
    add_blob(s,"base.h","wrong_root\n");
    add_blob(s,"Types/base.h","#pragma once\nlocal_base\n");
    add_blob(s,"Types/sub/leaf.h","leaf\n");
    add_blob(s,"Types/angle.h","#include <base.h>\n#include \"base.h\"\n#include <sub/leaf.h>\n");
    add_blob(s,"Types/quote.h","#include \"base.h\"\n");
    add_blob(s,"Types/macro.h","#define H <base.h>\n#include H\n");
    add_blob(s,"Types/sub/nested.h","#include <../base.h>\n");
    add_blob(s,"a.page","#include <Types/base.h>\n");
    add_blob(s,"root_only.h","wrong_fallback\n");
    add_blob(s,"Types/missing.h","#include <root_only.h>\n");
    add_blob(s,"Types/missing_quote.h","#include \"root_only.h\"\n");
    add_blob(s,"Types/escape.h","#include <../../base.h>\n");
    add_blob(s,"Types/absent.h","#include <no_such_header.h>\n");
    unsigned checks=0;
    auto test=[&](bool ok,const char* msg){require(ok,msg);++checks;};
    for(bool compact:{false,true}){
        auto run=[&](const char* path){return Processor(s,compact,{},ContextPolicy::serverengine).run({path});};
        auto angle=run("Types/angle.h");
        test(spelling(angle)=="local_base leaf","angle include or once policy");
        test(angle.occurrences.size()==3,"angle include provenance count");
        test(s.files[angle.occurrences.at(1).file].path=="Types/base.h","angle included wrong catalog file");
        for(const auto* path:{"Types/quote.h","Types/macro.h","Types/sub/nested.h","a.page"})
            test(spelling(run(path))=="local_base","relative include resolution failed");
        for(const auto* path:{"Types/missing.h","Types/missing_quote.h","Types/escape.h","Types/absent.h"}){
            bool rejected=false;try{(void)run(path);}catch(const v5::pp::Error& e){rejected=std::string_view(e.what()).find("include not in supplied catalog")!=std::string_view::npos;}
            test(rejected,"invalid include unexpectedly resolved");
        }
        test(spelling(Processor(s,compact).run({"Types/macro.h"}))=="wrong_root","strict policy changed");
    }
    auto a=Processor(s,false,{},ContextPolicy::serverengine).run({"Types/angle.h"});
    auto b=Processor(s,true,{},ContextPolicy::serverengine).run({"Types/angle.h"});
    test(a.digest()==b.digest(),"include provenance digest mismatch");
    std::cout<<"SERVERENGINE_INCLUDE_POLICY_PASS "<<checks<<" checks\n";
}
void self_test(){
    builtin_contract();
    include_policy_contract();
    Store s;add_blob(s,"common.h","#pragma once\nint common;\n");
    add_blob(s,"a.page","#define T int\n#include \"common.h\"\nT first;\nBASE v;\n");
    add_blob(s,"b.page","#ifdef T\n#error leaked\n#endif\n#define T double\n#include \"common.h\"\nT second;\nBASE w;\n");
    add_blob(s,prelude_name,"#define BASE float\n");
    for(bool compact:{false,true}){
        auto a=Processor(s,compact).run(roots_for("a.page",true));
        auto b=Processor(s,compact).run(roots_for("b.page",true));
        require(spelling(a)=="int common ; int first ; float v ;","bad first root");
        require(spelling(b)=="int common ; double second ; float w ;","macro or once leaked");
        require(a.occurrences.size()==3&&b.occurrences.size()==3,"prelude/include provenance");
    }
    auto a=Processor(s,false).run(roots_for("a.page",true));
    auto b=Processor(s,true).run(roots_for("a.page",true));require(a.digest()==b.digest(),"root digest differs");
    std::cout<<"INDEPENDENT_ROOT_CONTRACT_PASS 7 checks\n";
}
struct Stats {
    u64 occurrences=0,events=0,expansions=0,traces=0,synthetic=0,tokens=0,records=0,bytes=0,peak=0,steps=0;
    double setup=0,pp=0,verify=0;Digest digest;
};
int main(int argc,char** argv){try{
    if(argc==2&&std::string_view(argv[1])=="--self-test"){self_test();return 0;}
    if(argc!=7)throw v5::pp::Error("usage: project_pp_audit rounds workers root catalog entries predefines");
    int rounds=std::stoi(argv[1]);auto workers=static_cast<unsigned>(std::stoul(argv[2]));
    require(rounds>=1&&rounds<=30&&workers>=1&&workers<=64,"invalid rounds/workers");
    auto start=Clock::now();auto s=acquire(argv[3],manifest(argv[4]),false,workers);auto entries=manifest(argv[5]);
    auto prelude=read_file(argv[6]);bool has_prelude=!prelude.empty();if(has_prelude)add_blob(s,prelude_name,std::move(prelude));
    double acquire_ms=elapsed(start);std::vector<u64> reference(entries.size());
    for(int round=0;round<=rounds;++round)for(int arm=0;arm<2;++arm){
        bool compact=(round+arm)%2!=0;Stats x;
        for(std::size_t i=0;i<entries.size();++i){auto& e=entries[i];try{
            start=Clock::now();Processor processor(s,compact,{},ContextPolicy::serverengine);x.setup+=elapsed(start);
            start=Clock::now();auto r=processor.run(roots_for(e.path,has_prelude));x.pp+=elapsed(start);
            start=Clock::now();auto d=r.digest();if(round==0&&arm==0)reference[i]=d;
            else if(d!=reference[i])throw v5::pp::Error("independent root digest mismatch");
            x.digest.byte(static_cast<unsigned char>(e.role));x.digest.text(e.path);x.digest.word(d);x.verify+=elapsed(start);
            x.occurrences+=r.occurrences.size();x.events+=r.events.size();x.expansions+=r.expansions;x.traces+=r.traces.size();x.synthetic+=r.synthetic.size();
            x.tokens+=r.output.count;x.records+=compact?r.output.runs.size():r.output.dense.size();x.bytes+=r.output.bytes();x.peak=std::max(x.peak,r.bytes());x.steps+=r.steps;
        }catch(const std::exception& err){throw v5::pp::Error("root "+std::to_string(i+1)+"/"+std::to_string(entries.size())+" ["+e.role+"] "+e.path+": "+err.what());}}
        std::cout<<std::setprecision(10)<<"{\"arm\":\""<<(compact?"runs":"dense")<<"\",\"round\":"<<round
        <<",\"acquire_ms\":"<<acquire_ms<<",\"setup_ms\":"<<x.setup<<",\"pp_ms\":"<<x.pp<<",\"verify_ms\":"<<x.verify
        <<",\"files\":"<<s.files.size()<<",\"roots\":"<<entries.size()<<",\"raw_tokens\":"<<s.token_count()<<",\"raw_storage_bytes\":"<<s.payload_bytes()
        <<",\"occurrences\":"<<x.occurrences<<",\"events\":"<<x.events<<",\"expansions\":"<<x.expansions<<",\"traces\":"<<x.traces
        <<",\"synthetic\":"<<x.synthetic<<",\"output_tokens\":"<<x.tokens<<",\"output_records\":"<<x.records<<",\"sum_root_output_bytes\":"<<x.bytes
        <<",\"peak_root_retained_bytes\":"<<x.peak<<",\"steps\":"<<x.steps<<",\"digest\":\""<<std::hex<<x.digest.value<<std::dec<<"\",\"equivalent\":true}\n"<<std::flush;
    }
    return 0;
}catch(const std::exception& e){std::cerr<<"PROJECT_PP_FAILED "<<e.what()<<'\n';return 1;}}
