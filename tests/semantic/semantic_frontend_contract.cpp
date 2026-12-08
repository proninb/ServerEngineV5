#include "project/semantic/semantic_input.hpp"
#include "filesystem_path.hpp"
#include <chrono>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
namespace {
using namespace cw::server;namespace fs=std::filesystem;
constexpr operation_id op{93};unsigned checks=0;
void check(bool v,const char* label){++checks;if(!v)throw std::runtime_error(label);}
void put(const fs::path& p,std::string_view s){std::ofstream o(p,std::ios::binary);o.write(s.data(),static_cast<std::streamsize>(s.size()));check(static_cast<bool>(o),"write fixture");}
void prepare(const fs::path& path,unsigned workers,project_configuration& c,frontend_physical& p,frontend_contextual& f){diagnostic_collection d;check(succeeded(compose_project_configuration(path,op,d,c)),"compose");check(succeeded(prepare_frontend_physical(c,op,d,p,workers)),"physical");check(succeeded(prepare_frontend_contextual(c,p,op,d,f))&&d.empty(),"contextual");}
void contract(){
    auto dir=fs::current_path()/"semantic-name-fixture";check(fs::create_directory(dir),"fresh fixture");struct cleanup{fs::path p;~cleanup(){std::error_code e;fs::remove_all(p,e);}} guard{dir};
    put(dir/"project.json",R"({"version":1,"name":"Root","project":[{"name":"H","type":"header","path":"H.h"},{"name":"S","type":"source","path":"S.page"}],"preprocessor":{"predefines":[]}})");
    put(dir/"H.h","#define A B\n#include \"I.h\"\nA value;\n");put(dir/"I.h","int B;\n");put(dir/"S.page","A value;\n");
    for(auto w:{1u,8u}){project_configuration c;frontend_physical p;frontend_contextual f;prepare(dir/"project.json",w,c,p,f);string_table s;identity_space ids(s);check(f.roots().size()==2&&s.size()==0&&ids.size()==1,"no eager identity creation");
        std::vector<std::string> effective,raw;std::vector<file_id> files;std::vector<std::uint32_t> slots;unsigned nonids=0;
        for(const auto& r:f.roots()){semantic_token_input input(c,p,f,r,s);canonical_token t;for(;;){check(succeeded(input.next(t)),"cursor status");if(t.source.physical.kind==token_kind::invalid)break;
            check(c.snapshot(t.source.file).substr(t.source.physical.offset,t.source.physical.length)==t.source.spelling,"source provenance");
            if(t.identifier){check(s.get(t.identifier)==t.source.identifier,"effective spelling");effective.emplace_back(t.source.identifier);raw.emplace_back(t.source.spelling);files.push_back(t.source.file);slots.push_back(t.identifier.value());}else ++nonids;
        }check(succeeded(input.next(t))&&!t.identifier&&t.source.physical.kind==token_kind::invalid,"stable EOF");}
        check(effective==std::vector<std::string>{"B","B","value","A","value"},"header macro only");check(raw==std::vector<std::string>{"B","A","value","A","value"},"raw vs effective spelling");check(slots==std::vector<std::uint32_t>{1,1,2,3,2},"canonical order across roots");check(files[0]!=files[1]&&files[1]==c.headers()[0]&&files[3]==c.sources()[0],"include and root provenance");check(s.size()==3&&ids.size()==1&&nonids==4,"no WHO or keyword interning");
    }
    std::cout<<"SEMANTIC_FRONTEND_CONTRACT_PASS "<<checks<<" checks\n";
}
void capture(const fs::path& path,const fs::path& trace,unsigned workers){
    project_configuration c;frontend_physical p;frontend_contextual f;prepare(path,workers,c,p,f);string_table s;std::uint64_t tokens=0,names=0;
    const auto start=std::chrono::steady_clock::now();for(const auto& r:f.roots()){semantic_token_input input(c,p,f,r,s);canonical_token t;for(;;){if(!succeeded(input.next(t)))throw std::runtime_error("canonical input");if(t.source.physical.kind==token_kind::invalid)break;++tokens;if(t.identifier)++names;}}
    const auto ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    std::ofstream o(trace,std::ios::binary|std::ios::trunc);check(static_cast<bool>(o),"trace output");std::uint64_t count=0;
    for(const auto& r:f.roots()){frontend_token_cursor cursor(c,p,f,r);frontend_semantic_token t;while(cursor.next(t))if(t.physical.kind==token_kind::identifier){check(!t.identifier.empty()&&t.identifier.size()<=UINT32_MAX,"identifier range");auto id=s.find(t.identifier);check(static_cast<bool>(id),"captured spelling exists");auto n=static_cast<std::uint32_t>(t.identifier.size());for(unsigned k=0;k<4;++k)o.put(static_cast<char>((n>>(k*8))&255u));o.write(t.identifier.data(),static_cast<std::streamsize>(n));++count;}check(cursor.valid(),"capture cursor");}o.close();check(static_cast<bool>(o)&&count==names,"complete trace");
    std::cout<<std::setprecision(10)<<"{\"headers\":"<<c.headers().size()<<",\"sources\":"<<c.sources().size()<<",\"tokens\":"<<tokens<<",\"identifiers\":"<<names<<",\"strings\":"<<s.size()<<",\"string_bytes\":"<<s.byte_size()<<",\"string_storage_bytes\":"<<s.storage_bytes()<<",\"cursor_plus_intern_ms\":"<<ms<<",\"physical_ms\":"<<p.metrics().total_ms<<",\"contextual_ms\":"<<f.metrics().total_ms<<"}\n";
}
fs::path path(const char* arg){fs::path p;if(filesystem_path_from_utf8(arg,p)!=filesystem_path_result::success)throw std::runtime_error("path decode");return p;}
}
int main(int argc,char** argv){try{if(argc==1)contract();else if(argc==5&&std::string_view(argv[1])=="--capture")capture(path(argv[2]),path(argv[3]),static_cast<unsigned>(std::stoul(argv[4])));else throw std::runtime_error("invalid args");return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
