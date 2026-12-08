// Same audit protocol for independent original V4 and production V5 drivers.
#include "filesystem_path.hpp"
#ifdef V5_CONTEXTUAL_REFERENCE
#include "project/frontend/preprocessor_v2.hpp"
#include "project/frontend/semantic_input.hpp"
#include "project/frontend/source_discovery.hpp"
#include "project/string/string_table.hpp"
#else
#include "project/frontend/frontend_contextual.hpp"
#endif
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>
namespace {
using namespace cw::server;namespace fs=std::filesystem;
fs::path path(std::string_view s){fs::path p;if(filesystem_path_from_utf8(s,p)!=filesystem_path_result::success)throw std::runtime_error("UTF-8 path");return p;}
std::string utf8(const fs::path& p){std::string s;if(filesystem_path_to_utf8(p,s)!=filesystem_path_result::success)throw std::runtime_error("path encoding");return s;}
std::string audit_relative(const fs::path& p,const fs::path& dir){auto r=p.lexically_relative(dir);return utf8(r.empty()?p:r);}
void require(bool b,const char* msg){if(!b)throw std::runtime_error(msg);}
struct digest{std::uint64_t h=14695981039346656037ull,count=0;void byte(unsigned char b){h^=b;h*=1099511628211ull;}void word(std::uint64_t v){for(unsigned i=0;i<8;++i){byte(static_cast<unsigned char>(v));v>>=8;}}void text(std::string_view s){word(s.size());for(unsigned char c:s)byte(c);}void token(std::string_view p,token_kind k,std::uint32_t offset,std::uint32_t length,std::string_view raw,std::string_view name){++count;text(p);word(static_cast<unsigned>(k));word(offset);word(length);text(raw);text(name);}};
using edge=std::pair<std::string,std::string>;
void root_row(std::string_view name,const digest& d){std::cout<<"ROOT "<<std::quoted(std::string(name))<<' '<<d.count<<' '<<std::hex<<d.h<<std::dec<<'\n';}
void success(const std::vector<std::pair<std::string,digest>>& roots,const std::set<edge>& edges,const std::set<std::string>& files,std::uint64_t includes){std::cout<<"PASS\n";for(const auto& [name,d]:roots)root_row(name,d);for(const auto& [a,b]:edges)std::cout<<"EDGE "<<std::quoted(a)<<' '<<std::quoted(b)<<'\n';for(const auto& f:files)std::cout<<"FILE "<<std::quoted(f)<<'\n';std::cout<<"INCLUDES "<<includes<<'\n';}
void error(server_status status,unsigned id,std::string_view p,std::uint32_t offset,std::uint32_t length,std::string_view detail){std::cout<<"FAIL "<<static_cast<int>(status)<<' '<<id<<' '<<std::quoted(std::string(p))<<' '<<offset<<' '<<length<<' '<<std::quoted(std::string(detail))<<'\n';}
#ifdef V5_CONTEXTUAL_REFERENCE
void audit(const fs::path& project,const fs::path& spec){
    const auto dir=project.parent_path();file_context files;preprocessor_configuration cfg;cfg.root_directory=dir;
    std::vector<file_id> headers,sources;std::ifstream in(spec,std::ios::binary);require(static_cast<bool>(in),"read spec");char role;std::string name,value;
    while(in>>role>>std::quoted(name)){
        if(role=='P'){require(static_cast<bool>(in>>std::quoted(value)),"predefine spec");cfg.predefines.push_back({name,value});}
        else if(role=='I')cfg.include_directories.push_back(name);
        else {require(role=='H'||role=='S',"role");file_id id;require(succeeded(files.resolve(path(name),role=='H'?file_kind::header:file_kind::source,id)),"V4 resolve");(role=='H'?headers:sources).push_back(id);}
    }
    require(in.eof(),"bad spec");
    lexical_generation lexical;require(succeeded(prepare_source_lexical_state(files,lexical,nullptr,initial_lexical_scope::source_only)),"V4 initial lexical");
    auto file_name=[&](file_id id){const auto v=files.path(id);return audit_relative(fs::path(v.begin(),v.end()),dir);};
    auto file_text=[&](file_id id){return files.content(id);};
    prepared_include_closure_v2 closure;if(!headers.empty())require(succeeded(prepare_header_include_closure_v2(files,headers,cfg,closure)),"V4 header physical");
    string_table strings;preprocessor_v2_failure failure;semantic_preprocessor_v2 pp{files,closure.view(),cfg,strings,&failure};
    std::vector<std::pair<std::string,digest>> rows;std::uint64_t includes=0;
    for(auto root:headers){auto status=pp.start(root);digest d;std::string cached;file_id previous{};
        while(succeeded(status)&&!pp.finished()){
            const auto* t=pp.current();require(t!=nullptr,"V4 header cursor");if(t->file!=previous){cached=file_name(t->file);previous=t->file;}
            d.token(cached,t->kind,t->source_offset,t->source_length,pp.current_spelling(),t->kind==token_kind::identifier?strings.get(t->identifier):std::string_view{});
            status=pp.advance();
        }
        if(!succeeded(status)){error(status,2019,file_name(failure.file),failure.source.offset,failure.source.length,failure.detail);return;}
        includes+=pp.active_include_count();rows.emplace_back(file_name(root),d);
    }
    semantic_input source{files,lexical,cfg,strings};
    for(auto root:sources){auto status=source.start(root,semantic_input_mode::source);digest d;const auto n=file_name(root);const auto bytes=file_text(root);
        while(succeeded(status)&&!source.finished()){
            semantic_token t;status=source.next(t);if(!succeeded(status)||t.kind==token_kind::invalid)break;
            d.token(n,t.kind,t.source_offset,t.source_length,bytes.substr(t.source_offset,t.source_length),t.kind==token_kind::identifier?strings.get(t.identifier):std::string_view{});
        }
        if(!succeeded(status)){const auto& f=source.failure();error(status,2017,file_name(f.file),f.source.offset,f.source.length,f.detail);return;}
        rows.emplace_back(n,d);
    }
    require(succeeded(files.finalize_dependency_topology()),"V4 finalize active dependencies");
    std::set<edge> edges;std::set<std::string> registered;for(std::size_t i=0;i<files.size();++i){file_id id{static_cast<std::uint32_t>(i+1)};if(files.kind(id)==file_kind::header||files.kind(id)==file_kind::source)registered.insert(file_name(id));if(files.kind(id)==file_kind::header)for(auto target:files.dependencies(id))edges.emplace(file_name(id),file_name(target));}
    success(rows,edges,registered,includes);
}
#else
constexpr operation_id op{73};
void audit(const fs::path& project,const fs::path& spec,unsigned workers,const fs::path& metrics){
    auto start=std::chrono::steady_clock::now();project_configuration cfg;diagnostic_collection diagnostics;auto status=compose_project_configuration(project,op,diagnostics,cfg);require(succeeded(status),"compose");
    const auto compose_ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    // Write the exact root order and macro/include configuration for the independent V4 oracle.
    std::ofstream out(spec,std::ios::binary|std::ios::trunc);require(static_cast<bool>(out),"write spec");
    for(auto id:cfg.headers())out<<"H "<<std::quoted(utf8(cfg.find(id)->path))<<'\n';
    for(auto id:cfg.sources())out<<"S "<<std::quoted(utf8(cfg.find(id)->path))<<'\n';
    for(const auto& p:cfg.preprocessor().predefines)out<<"P "<<std::quoted(p.name)<<' '<<std::quoted(p.replacement)<<'\n';
    for(const auto& p:cfg.preprocessor().include_directories)out<<"I "<<std::quoted(p)<<'\n';
    out.close();require(static_cast<bool>(out),"spec write");
    frontend_physical physical;status=prepare_frontend_physical(cfg,op,diagnostics,physical,workers);require(succeeded(status),"physical preparation");
    frontend_contextual contextual;const auto old_edges=cfg.edges().size();status=prepare_frontend_contextual(cfg,physical,op,diagnostics,contextual);
    if(!succeeded(status)){
        require(contextual.roots().empty()&&cfg.edges().size()==old_edges,"failure rollback");require(diagnostics.records().size()==1,"expected one diagnostic");const auto& d=diagnostics.records()[0];require(d.operation==op&&d.location.has_position(),"diagnostic provenance");
        error(status,d.id.value(),audit_relative(d.location.file,project.parent_path()),d.location.offset,d.location.length,d.detail);return;
    }
    require(diagnostics.empty(),"unexpected diagnostics");
    auto file_name=[&](file_id id){return audit_relative(cfg.find(id)->path,project.parent_path());};
    std::vector<std::pair<std::string,digest>> rows;std::uint64_t tokens=0;
    for(const auto& root:contextual.roots()){
        frontend_token_cursor cursor(cfg,physical,contextual,root);frontend_semantic_token t;digest d;file_id previous{};std::string cached;
        while(cursor.next(t)){if(t.file!=previous){cached=file_name(t.file);previous=t.file;}d.token(cached,t.physical.kind,t.physical.offset,t.physical.length,t.spelling,t.identifier);}
        require(cursor.valid(),"V5 cursor");tokens+=d.count;rows.emplace_back(file_name(root.file),d);
        if(cfg.find(root.file)->kind==file_kind::source)require(root.run_count<=1&&root.occurrence_count==1,"Source uses direct range");
    }
    std::set<edge> edges;for(const auto& e:cfg.edges().subspan(old_edges))edges.emplace(file_name(e.from),file_name(e.to));
    const auto& m=contextual.metrics();require(edges.size()==m.unique_edges&&cfg.edges().size()-old_edges==edges.size(),"deduplicated active edges");
    require(!succeeded(prepare_frontend_contextual(cfg,physical,op,diagnostics,contextual)),"second publication rejected");
    std::set<std::string> registered;for(std::size_t i=0;i<cfg.files().size();++i){file_id id{static_cast<std::uint32_t>(i+1)};if(physical.find(id))registered.insert(file_name(id));}
    success(rows,edges,registered,m.active_includes);
    std::ofstream stats(metrics,std::ios::binary|std::ios::trunc);require(static_cast<bool>(stats),"metrics");stats<<std::setprecision(10)<<"{\"compose_ms\":"<<compose_ms<<",\"physical_ms\":"<<physical.metrics().total_ms<<",\"header_ms\":"<<m.header_ms<<",\"source_ms\":"<<m.source_ms<<",\"contextual_ms\":"<<m.total_ms<<",\"headers\":"<<cfg.headers().size()<<",\"sources\":"<<cfg.sources().size()<<",\"catalog_files\":"<<cfg.files().size()<<",\"reads\":"<<physical.metrics().reads<<",\"tokens\":"<<tokens<<",\"runs\":"<<m.runs<<",\"occurrences\":"<<contextual.occurrences().size()<<",\"active_includes\":"<<m.active_includes<<",\"edges\":"<<m.unique_edges<<",\"replaced\":"<<m.replaced<<",\"elided\":"<<m.elided<<"}\n";
}
#endif
}
int main(int argc,char** argv){try{
#ifdef V5_CONTEXTUAL_REFERENCE
    require(argc==3,"project spec");audit(path(argv[1]),path(argv[2]));
#else
    require(argc==5,"project spec workers metrics");audit(path(argv[1]),path(argv[2]),static_cast<unsigned>(std::stoul(argv[3])),path(argv[4]));
#endif
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
