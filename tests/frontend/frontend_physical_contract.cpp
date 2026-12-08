#include "project/frontend/frontend_physical.hpp"
#include "filesystem_path.hpp"
#include <chrono>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
namespace {
using namespace cw::server;
namespace fs=std::filesystem;
constexpr operation_id op{73};
int checks=0;
void check(bool value,const char* label){++checks;if(!value)throw std::runtime_error(label);}
void put(const fs::path& path,std::string_view s){fs::create_directories(path.parent_path());std::ofstream f(path,std::ios::binary|std::ios::trunc);f.write(s.data(),static_cast<std::streamsize>(s.size()));if(!f)throw std::runtime_error("fixture write");}
std::string item(std::string_view type,std::string_view path){return "{\"name\":\""+std::string(path)+"\",\"type\":\""+std::string(type)+"\",\"path\":\""+std::string(path)+"\"}";}
std::string root(std::string_view items,std::string_view dirs="[]"){return "{\"version\":1,\"name\":\"Root\",\"project\":["+std::string(items)+"],\"preprocessor\":{\"predefines\":[],\"include_directories\":"+std::string(dirs)+"}}";}
struct digest {
    std::uint64_t h=14695981039346656037ull;
    void byte(unsigned char b){h^=b;h*=1099511628211ull;}
    void word(std::uint64_t v){for(unsigned i=0;i<8;++i){byte(static_cast<unsigned char>(v));v>>=8;}}
    void text(std::string_view v){word(v.size());for(unsigned char c:v)byte(c);}
};
std::string utf8(const fs::path& p){std::string s;if(filesystem_path_to_utf8(p,s)!=filesystem_path_result::success)throw std::runtime_error("path conversion");return s;}
std::uint64_t fingerprint(const project_configuration& cfg,const frontend_physical& result){
    digest d;d.word(cfg.files().size());
    for(std::size_t i=0;i<cfg.files().size();++i){const file_id id{static_cast<std::uint32_t>(i+1)};const auto& e=cfg.files()[i];d.word(id.value());d.word(static_cast<unsigned>(e.kind));d.text(utf8(e.path));d.word(e.snapshot_slot);d.text(cfg.snapshot(id));const auto* f=result.find(id);d.word(f!=nullptr);if(!f)continue;d.word(static_cast<unsigned>(f->state));d.word(f->tokens.token_count());for(auto w:f->tokens.words())d.word(w);for(auto a:f->tokens.directives()){d.word(a.word_offset);d.word(a.source_base);}d.word(f->error.offset);d.word(f->error.length);d.word(static_cast<unsigned>(f->error.reason));d.word(f->includes.size());for(auto a:f->includes){d.word(a.target.value());d.word(a.locator.offset);d.word(a.locator.length);d.word(static_cast<unsigned>(result.effective_state(a)));}}
    return d.h;
}
void compose(const fs::path& path,project_configuration& cfg,diagnostic_collection& d){check(succeeded(compose_project_configuration(path,op,d,cfg)),"compose");}
void contract(){
    const auto dir=fs::current_path()/"frontend-physical-fixture";
    if(!fs::create_directory(dir))throw std::runtime_error("fixture exists");
    struct cleanup {fs::path dir;~cleanup(){std::error_code e;fs::remove_all(dir,e);}} guard{dir};
    const auto manifest=dir/"project.json";
    put(manifest,root(item("header","A.h")+","+item("header","./A.h")+","+item("source","P.page")+","+item("assign","A.assign"),R"(["inc","inc2"])"));
    put(dir/"A.h","#pragma once\n#include \"X.h\"\n#include <X.h>\n#ifdef INACTIVE\n#include \"missing.h\"\n#include \"bad.h\"\n#endif\n#include BAD\n#include \"P.page\"\nstruct A { int x; };\n");
    put(dir/"P.page","#include \"A.h\"\nA value;\n");
    put(dir/"X.h","#include \"A.h\"\nint local;\n");put(dir/"inc/X.h","int ordered;\n");put(dir/"inc2/X.h","int second;\n");put(dir/"bad.h","/* unterminated");put(dir/"A.assign","dst=src\n");
    std::uint64_t expected=0;
    for(unsigned workers:{1u,2u,8u}){
        project_configuration cfg;diagnostic_collection d;compose(manifest,cfg,d);
        check(cfg.files().size()==4&&cfg.headers().size()==1&&cfg.sources().size()==1,"physical roots");
        auto manifest_view=cfg.snapshot(file_id{1});auto manifest_address=manifest_view.data();const auto edges=cfg.edges().size(),nodes=cfg.tree().size();
        frontend_physical f;check(succeeded(prepare_frontend_physical(cfg,op,d,f,workers)),"physical closure");check(d.empty(),"speculative errors not emitted");
        check(cfg.files().size()==7&&cfg.headers().size()==1&&cfg.sources().size()==1,"one append-only catalog, include IDs not roots");
        check(cfg.edges().size()==edges&&cfg.tree().size()==nodes,"declaration tree and active edges untouched");
        check(cfg.snapshot(file_id{1}).data()==manifest_address&&cfg.snapshot(file_id{1})==manifest_view,"stable snapshot identity");
        check(f.metrics().reads==5&&f.metrics().include_files==3,"one read per physical input");
        const auto* a=f.find(cfg.headers()[0]);check(a&&a->state==frontend_file_state::ready&&a->includes.size()==6,"directive candidates");
        check(a->includes[0].target==file_id{5}&&cfg.snapshot(file_id{5}).find("local")!=std::string_view::npos,"quoted local first");
        check(a->includes[1].target==file_id{6}&&cfg.snapshot(file_id{6}).find("ordered")!=std::string_view::npos,"angle first configured directory");
        check(f.effective_state(a->includes[2])==frontend_file_state::missing,"missing candidate");
        check(f.effective_state(a->includes[3])==frontend_file_state::lexical_error&&f.find(file_id{7})->error.reason==lexical_error_reason::unterminated_block_comment,"deferred include lexical error");
        check(f.effective_state(a->includes[4])==frontend_file_state::invalid&&f.effective_state(a->includes[5])==frontend_file_state::invalid,"invalid directive/conflicting kind");
        check(f.find(file_id{5})->includes[0].target==cfg.headers()[0],"cycle reuses identity");
        check(f.find(cfg.sources()[0])->includes[0].target==cfg.headers()[0],"source candidate uses same ID");
        const auto before=cfg.snapshot(file_id{5}).data();check(succeeded(prepare_project_assigns(cfg,op,d)),"assign after frontend");check(cfg.snapshot(file_id{5}).data()==before,"assign cannot invalidate source views");
        check(cfg.assign_source(cfg.assign_records()[0])=="src","assign contract");
        const auto got=fingerprint(cfg,f);if(!expected)expected=got;check(got==expected,"worker-count deterministic");
        check(!succeeded(prepare_frontend_physical(cfg,op,d,f,workers)),"no second acquisition");check(fingerprint(cfg,f)==expected,"rejected reentry leaves snapshot and output untouched");
    }
    put(dir/"Broken.h","/* unterminated");put(manifest,root(item("header","Broken.h")+","+item("source","missing.page")));
    project_configuration cfg;diagnostic_collection d;compose(manifest,cfg,d);frontend_physical f;
    check(!succeeded(prepare_frontend_physical(cfg,op,d,f,8)),"missing root fails");check(d.records().size()==1&&d.records()[0].id.value()==2011,"acquisition precedence");
    check(cfg.files().size()==3&&cfg.snapshot(file_id{2}).empty()&&!f.find(file_id{2}),"root failure rollback");
    put(dir/"missing.page","int x;\n");d.clear();check(!succeeded(prepare_frontend_physical(cfg,op,d,f,8)),"root lexical fails");
    // Frozen V4 reports an unterminated block comment at the last byte,
    // not the opening slash: position - 1, length 1. Preserve exact range.
    check(d.records().size()==1,"one production lexical diagnostic");
    const auto& lexical=d.records()[0];
    const auto& loc=lexical.location;
    if(lexical.id.value()!=2017||loc.offset!=14||loc.length!=1||loc.line!=1||loc.column!=15){
        std::cerr<<"lexical diagnostic: id="<<lexical.id.value()<<" offset="<<loc.offset
            <<" length="<<loc.length<<" line="<<loc.line<<" column="<<loc.column
            <<" detail="<<lexical.detail<<'\n';
    }
    check(lexical.id.value()==2017&&lexical.operation==op,"production lexical diagnostic identity");
    check(loc.has_position()&&loc.file==cfg.find(file_id{2})->path&&loc.offset==14&&loc.length==1&&loc.line==1&&loc.column==15,"production lexical diagnostic location");
    check(lexical.detail==lexical_error_message(lexical_error_reason::unterminated_block_comment),"production lexical diagnostic detail");
    check(d.sources().line_text(loc.file_id,1)=="/* unterminated","production lexical diagnostic source snapshot");
    put(dir/"Broken.h","int x;\n");d.clear();check(succeeded(prepare_frontend_physical(cfg,op,d,f,8)),"retry after failure");
    // Absolute locator and empty snapshot are checked separately.
    put(dir/"empty.h","");put(dir/"Only.h","#include \""+utf8(dir/"empty.h")+"\"\n");put(manifest,root(item("header","Only.h")));
    project_configuration cfg2;compose(manifest,cfg2,d);frontend_physical f2;check(succeeded(prepare_frontend_physical(cfg2,op,d,f2,2)),"absolute include");
    check(cfg2.files().size()==3&&f2.find(file_id{3})->state==frontend_file_state::ready&&cfg2.files()[2].snapshot_slot!=no_project_node&&cfg2.snapshot(file_id{3}).empty(),"empty file acquired distinctly from missing");
    std::cout<<"FRONTEND_PHYSICAL_CONTRACT_PASS "<<checks<<" checks\n";
}
void audit(const fs::path& project,unsigned workers,const fs::path& paths){
    project_configuration cfg;diagnostic_collection d;const auto start=std::chrono::steady_clock::now();
    auto status=compose_project_configuration(project,op,d,cfg);
    const auto compose_ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    frontend_physical f;if(succeeded(status))status=prepare_frontend_physical(cfg,op,d,f,workers);
    if(!succeeded(status)){for(const auto& e:d.records())std::cerr<<e.id.value()<<" "<<utf8(e.location.file)<<":"<<e.location.line<<":"<<e.location.column<<" "<<e.detail<<"\n";throw std::runtime_error("real physical preparation failed: "+std::to_string(static_cast<int>(status)));}
    const auto& m=f.metrics();std::size_t ready=0,failed=0,missing=0,invalid=0,acquired=0;std::ofstream list(paths,std::ios::binary|std::ios::trunc);if(!list)throw std::runtime_error("path list");
    for(std::size_t i=0;i<cfg.files().size();++i){const file_id id{static_cast<std::uint32_t>(i+1)};const auto* file=f.find(id);if(!file)continue;if(file->state==frontend_file_state::ready)++ready;else ++failed;
        if(cfg.files()[i].snapshot_slot!=no_project_node){++acquired;list<<std::quoted(utf8(cfg.files()[i].path))<<'\n';}
        for(const auto& c:file->includes){auto s=f.effective_state(c);missing+=s==frontend_file_state::missing;invalid+=s==frontend_file_state::invalid;}}
    list.close();if(!list)throw std::runtime_error("write path list");
    std::cout<<std::setprecision(10)<<"{\"workers\":"<<workers<<",\"compose_ms\":"<<compose_ms<<",\"total_ms\":"<<m.total_ms<<",\"acquisition_ms\":"<<m.acquisition_ms<<",\"discovery_ms\":"<<m.discovery_ms<<",\"catalog_files\":"<<cfg.files().size()<<",\"headers\":"<<cfg.headers().size()<<",\"sources\":"<<cfg.sources().size()<<",\"reads\":"<<m.reads<<",\"source_bytes\":"<<m.source_bytes<<",\"tokens\":"<<m.tokens<<",\"words\":"<<m.words<<",\"token_storage_bytes\":"<<m.token_storage_bytes<<",\"include_files\":"<<m.include_files<<",\"include_candidates\":"<<m.include_candidates<<",\"ready\":"<<ready<<",\"failed\":"<<failed<<",\"acquired\":"<<acquired<<",\"missing_candidates\":"<<missing<<",\"invalid_candidates\":"<<invalid<<",\"digest\":\""<<std::hex<<fingerprint(cfg,f)<<"\"}\n";
}
}
int main(int argc,char** argv){try{if(argc==1)contract();else if(argc==5&&std::string_view(argv[1])=="--audit")audit(fs::path(std::u8string(std::string_view(argv[2]).begin(),std::string_view(argv[2]).end())),static_cast<unsigned>(std::stoul(argv[3])),fs::path(std::u8string(std::string_view(argv[4]).begin(),std::string_view(argv[4]).end())));else throw std::runtime_error("usage: --audit project workers paths-output");return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
