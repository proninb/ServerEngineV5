#include "project/frontend/frontend_contextual.hpp"
#include "filesystem_path.hpp"
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
namespace {
using namespace cw::server;namespace fs=std::filesystem;
constexpr operation_id op{91};unsigned checks=0;
void check(bool ok,const char* label){++checks;if(!ok)throw std::runtime_error(label);}
void put(const fs::path& file,std::string_view bytes){std::ofstream out(file,std::ios::binary|std::ios::trunc);out.write(bytes.data(),static_cast<std::streamsize>(bytes.size()));if(!out)throw std::runtime_error("fixture write");}
std::vector<std::string> spellings(const project_configuration& c,const frontend_physical& p,const frontend_contextual& f,const frontend_root& r){frontend_token_cursor cursor(c,p,f,r);frontend_semantic_token t;std::vector<std::string> v;while(cursor.next(t))v.emplace_back(t.physical.kind==token_kind::identifier?t.identifier:t.spelling);check(cursor.valid(),"cursor valid");return v;}
void test(){
    const auto dir=fs::current_path()/"contextual-fixture";if(!fs::create_directory(dir))throw std::runtime_error("fixture exists");struct cleanup{fs::path p;~cleanup(){std::error_code e;fs::remove_all(p,e);}} guard{dir};
    auto manifest=dir/"project.json";
    put(manifest,R"({"version":1,"name":"Root","project":[{"name":"A","type":"header","path":"A.h"},{"name":"B","type":"header","path":"B.h"},{"name":"S","type":"source","path":"S.page"}],"preprocessor":{"predefines":[{"name":"CFG","replacement":"Configured"}]}})");
    put(dir/"A.h","#define A B\n#define B C\n#define C B\n#define EMPTY\n#define FLAG\n#include \"X.h\"\n#include \"X.h\"\nA EMPTY v; CFG c;\n");
    put(dir/"B.h","#ifdef FLAG\nwrong;\n#else\nright;\n#endif\n#include \"X.h\"\nA v; CFG c;\n");
    put(dir/"X.h","#pragma once\nint x;\n");put(dir/"S.page","A v; CFG c;\n");
    for(unsigned w:{1u,8u}){
        project_configuration c;diagnostic_collection d;frontend_physical p;frontend_contextual f;
        check(succeeded(compose_project_configuration(manifest,op,d,c)),"compose");check(succeeded(prepare_frontend_physical(c,op,d,p,w)),"physical");
        auto before=c.edges().size();auto text=c.snapshot(c.headers()[0]);auto address=text.data();
        check(succeeded(prepare_frontend_contextual(c,p,op,d,f)),"contextual");check(d.empty(),"no errors");check(c.snapshot(c.headers()[0]).data()==address,"snapshot stable");
        check(f.roots().size()==3&&f.occurrences().size()==5,"independent include occurrences");
        check(f.metrics().active_includes==3&&f.metrics().unique_edges==2&&c.edges().size()==before+2,"active once edges");
        check(f.metrics().replaced==3&&f.metrics().elided==1,"expansion counters");
        check(spellings(c,p,f,f.roots()[0])==std::vector<std::string>{"int","x",";","B","v",";","Configured","c",";"},"cycle, elision, config");
        check(spellings(c,p,f,f.roots()[1])==std::vector<std::string>{"right",";","int","x",";","A","v",";","Configured","c",";"},"macro and once reset");
        check(spellings(c,p,f,f.roots()[2])==std::vector<std::string>{"A","v",";","CFG","c",";"}&&f.roots()[2].run_count==1,"Source direct, no predefines");
        check(f.occurrences()[1].parent==0&&f.occurrences()[3].parent==2,"include occurrence ancestry");
        auto old=f.runs().size();check(!succeeded(prepare_frontend_contextual(c,p,op,d,f))&&f.runs().size()==old&&c.edges().size()==before+2,"one-shot publication");
    }
    put(dir/"S.page","int x;\n#include \"X.h\"\n");
    project_configuration c;diagnostic_collection d;frontend_physical p;frontend_contextual f;
    check(succeeded(compose_project_configuration(manifest,op,d,c)),"failure compose");check(succeeded(prepare_frontend_physical(c,op,d,p,4)),"failure physical");auto before=c.edges().size();
    check(!succeeded(prepare_frontend_contextual(c,p,op,d,f)),"Source rejects directive");check(f.roots().empty()&&c.edges().size()==before,"rollback after successful Header projections");check(d.records().size()==1,"one error");const auto& e=d.records()[0];
    check(e.id.value()==2017&&e.operation==op&&e.location.offset==7&&e.location.line==2&&e.location.column==1,"exact Source diagnostic");
    std::cout<<"FRONTEND_CONTEXTUAL_CONTRACT_PASS "<<checks<<" checks\n";
}
}
int main(){try{test();return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
