#include "frontend_physical.hpp"
#include "../file/source_snapshot.hpp"
#include "../project_path.hpp"
#include "../../filesystem_path.hpp"
#include "../../diagnostics/compiler_diagnostics.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <limits>
#include <stdexcept>
#include <thread>
#include <utility>
namespace cw::server {
namespace {
using clock_type=std::chrono::steady_clock;
double ms(clock_type::time_point start) {return std::chrono::duration<double,std::milli>(clock_type::now()-start).count();}
bool input(file_kind k) {return k==file_kind::header||k==file_kind::source;}
server_status read_status(snapshot_result r) {return r==snapshot_result::missing?server_status::project_configuration_invalid:server_status::io_error;}
const char* read_detail(snapshot_result r) {
    switch(r){case snapshot_result::missing:return "Project source file does not exist";
    case snapshot_result::changed_during_read:return "Project source changed during stable acquisition";
    case snapshot_result::allocation_failed:return "Cannot allocate Project source snapshot";
    default:return "Cannot acquire Project source snapshot";}
}
struct job final {std::string bytes; snapshot_result read=snapshot_result::failed; server_status lex=server_status::io_error; lexical_error error; lexical_stream tokens;};
}
class frontend_builder final {
public:
    frontend_builder(project_configuration& cfg,operation_id op,diagnostic_collection& d,unsigned workers):cfg(cfg),op(op),diagnostics(d),workers(workers),initial_files(cfg.catalog.size()),initial_snapshots(cfg.snapshots.size()){}
    ~frontend_builder() {
        if(committed) return;
        for(auto& f:cfg.catalog) if(f.snapshot_slot!=no_project_node&&f.snapshot_slot>=initial_snapshots) f.snapshot_slot=no_project_node;
        cfg.snapshots.resize(initial_snapshots);
        // Erase newly registered physical IDs without resolving filesystem paths
        // or allocating during failure cleanup.
        for(auto it=cfg.lookup.begin();it!=cfg.lookup.end();) {
            if(it->second.value()>initial_files) it=cfg.lookup.erase(it);else ++it;
        }
        cfg.catalog.resize(initial_files);
    }
    server_status run(frontend_physical& out) {
        if(!workers||workers>64||cfg.catalog.empty()||cfg.frontend_prepared) return server_status::project_configuration_invalid;
        auto start=clock_type::now();
        candidate.slots.resize(cfg.catalog.size());
        std::vector<file_id> frontier;
        for(std::size_t i=0;i<cfg.catalog.size();++i) if(input(cfg.catalog[i].kind)) {
            if(cfg.catalog[i].snapshot_slot!=no_project_node) return server_status::project_configuration_invalid;
            frontier.emplace_back(static_cast<std::uint32_t>(i+1));
        }
        for(const auto& s:cfg.pp.include_directories) {
            std::filesystem::path dir;
            if(filesystem_path_from_utf8(s,dir)!=filesystem_path_result::success) return server_status::project_configuration_invalid;
            directories.push_back(cfg.pp.root_directory/dir);
        }
        bool roots=true;
        while(!frontier.empty()) {
            const auto status=acquire(frontier,roots);if(!succeeded(status)) return status;
            roots=false;auto discover_start=clock_type::now();
            std::vector<file_id> next;
            for(auto id:frontier) if(candidate.slots[id.value()-1].state==frontend_file_state::ready) {
                const auto result=discover(id,next);if(!succeeded(result))return result;
            }
            candidate.profile.discovery_ms+=ms(discover_start);
            frontier=std::move(next);
        }
        candidate.profile.include_files=cfg.catalog.size()-initial_files;
        candidate.profile.total_ms=ms(start);
        // No mutable view escapes the build. The caller receives only frozen slots.
        out.slots.swap(candidate.slots);out.profile=candidate.profile;cfg.frontend_prepared=true;committed=true;
        return server_status::success;
    }
private:
    server_status acquire(const std::vector<file_id>& ids,bool roots) {
        const auto started=clock_type::now();std::vector<job> jobs(ids.size());std::atomic<std::size_t> next{0};
        const auto work=[&] {
            for(;;) {
                const auto i=next.fetch_add(1,std::memory_order_relaxed);if(i>=jobs.size())return;
                auto& j=jobs[i];const auto id=ids[i];
                j.read=read_source_snapshot(cfg.catalog[id.value()-1].path,j.bytes);
                if(j.read==snapshot_result::acquired) j.lex=lexer::tokenize(id,j.bytes,j.tokens,&j.error);
            }
        };
        const auto count=(std::min)(std::size_t{workers},jobs.size());
        if(count==1)work();else {std::vector<std::jthread> pool;pool.reserve(count);for(std::size_t i=0;i<count;++i)pool.emplace_back(work);}
        candidate.profile.reads+=jobs.size();
        if(roots) {
            // All root acquisition failures take precedence over lexical failures.
            for(std::size_t i=0;i<jobs.size();++i) if(jobs[i].read!=snapshot_result::acquired) {
                const auto status=read_status(jobs[i].read);
                diagnostics.emit(diagnostic(diagnostics::project_configuration_read_failed,op).file(cfg.catalog[ids[i].value()-1].path).detail(read_detail(jobs[i].read)).build());
                return status;
            }
            for(std::size_t i=0;i<jobs.size();++i) if(!succeeded(jobs[i].lex)) {
                auto& j=jobs[i];const auto& path=cfg.catalog[ids[i].value()-1].path;
                if(j.error.reason!=lexical_error_reason::none) {
                    const auto source=diagnostics.add_source(path,std::move(j.bytes));
                    emit_compiler_failure(diagnostics,op,compiler_failure_kind::lexical,diagnostics.locate(source,j.error.offset,j.error.length),lexical_error_message(j.error.reason));
                }
                else diagnostics.emit(diagnostic(diagnostics::project_lexical_error,op).file(path).detail("Cannot prepare lexical token stream").build());
                return j.lex;
            }
        }
        if(jobs.size()>no_project_node-cfg.snapshots.size()) return server_status::io_error;
        cfg.snapshots.reserve(cfg.snapshots.size()+jobs.size());
        for(std::size_t i=0;i<jobs.size();++i) {
            auto& j=jobs[i];auto& f=candidate.slots[ids[i].value()-1];
            if(j.read!=snapshot_result::acquired) {
                f.state=j.read==snapshot_result::missing?frontend_file_state::missing:frontend_file_state::io_error;continue;
            }
            auto& input_file=cfg.catalog[ids[i].value()-1];
            const auto size=j.bytes.size();
            auto snapshot=std::make_unique<const std::string>(std::move(j.bytes));
            input_file.snapshot_slot=static_cast<std::uint32_t>(cfg.snapshots.size());
            cfg.snapshots.push_back(std::move(snapshot));
            candidate.profile.source_bytes+=size;
            if(!succeeded(j.lex)) {
                f.error=j.error;f.state=j.lex==server_status::io_error?frontend_file_state::io_error:frontend_file_state::lexical_error;continue;
            }
            f.state=frontend_file_state::ready;f.tokens=std::move(j.tokens);
            candidate.profile.tokens+=f.tokens.token_count();candidate.profile.words+=f.tokens.word_count();candidate.profile.token_storage_bytes+=f.tokens.storage_bytes();
        }
        candidate.profile.acquisition_ms+=ms(started);return server_status::success;
    }
    server_status discover(file_id id,std::vector<file_id>& next) {
        auto& f=candidate.slots[id.value()-1];const auto words=f.tokens.words();
        const auto text=cfg.snapshot(id);
        for(auto a:f.tokens.directives()) {
            auto position=std::size_t{a.word_offset};auto base=a.source_base;physical_token directive;
            if(!decode_physical_token(words,position,base,directive)) return server_status::project_artifact_invalid;
            if(directive.kind!=token_kind::pp_include) continue;
            physical_token argument,token;std::size_t count=0;bool end=false;
            while(decode_physical_token(words,position,base,token)) {
                if(token.kind==token_kind::pp_end){end=true;break;}if(count++==0)argument=token;
            }
            if(!end)return server_status::project_artifact_invalid;
            frontend_include record;record.locator={directive.offset,directive.length};
            if(count==1&&(argument.kind==token_kind::header_name_quoted||argument.kind==token_kind::header_name_angled)) {
                record.locator={argument.offset,argument.length};
                if(argument.offset>text.size()||argument.length>text.size()-argument.offset)return server_status::project_artifact_invalid;
                const auto status=resolve(id,text.substr(argument.offset,argument.length),argument.kind==token_kind::header_name_quoted,record,next);
                if(!succeeded(status))return status;
            }
            f.includes.push_back(record);++candidate.profile.include_candidates;
        }
        return server_status::success;
    }
    server_status resolve(file_id from,std::string_view spelling,bool quoted,frontend_include& record,std::vector<file_id>& next) {
        if(spelling.size()<3||spelling.front()!=(quoted?'"':'<')||spelling.back()!=(quoted?'"':'>'))return server_status::success;
        std::filesystem::path locator;
        if(filesystem_path_from_utf8(spelling.substr(1,spelling.size()-2),locator)!=filesystem_path_result::success)return server_status::success;
        std::filesystem::path selected;bool found=false,io=false;
        const auto probe=[&](const std::filesystem::path& path){
            if(found||io)return;
            std::error_code ec;const bool regular=std::filesystem::is_regular_file(path,ec);
            if(ec&&ec!=std::errc::no_such_file_or_directory&&ec!=std::errc::not_a_directory){io=true;return;}
            if(regular){selected=path;found=true;}
        };
        if(locator.is_absolute())probe(locator);
        else {
            const auto local=cfg.catalog[from.value()-1].path.parent_path()/locator;
            if(quoted)probe(local);
            for(const auto& dir:directories){if(found||io)break;probe(dir/locator);}
            if(!quoted)probe(local);
        }
        if(io){record.state=frontend_file_state::io_error;return server_status::success;}
        if(!found){record.state=frontend_file_state::missing;return server_status::success;}
        std::filesystem::path path;filesystem_path_key key;
        if(resolve_project_path(selected,path)!=project_path_result::success||make_filesystem_path_key(path,key)!=filesystem_path_result::success){record.state=frontend_file_state::io_error;return server_status::success;}
        const auto existing=cfg.lookup.find(key);
        if(existing!=cfg.lookup.end()) {
            if(cfg.catalog[existing->second.value()-1].kind!=file_kind::header)return server_status::success;
            record.target=existing->second;
        } else {
            if(cfg.catalog.size()>=no_project_node-1)return server_status::io_error;
            const file_id id{static_cast<std::uint32_t>(cfg.catalog.size()+1)};
            cfg.catalog.push_back({std::move(path),file_kind::header,no_project_node});
            cfg.lookup.emplace(std::move(key),id);candidate.slots.emplace_back();next.push_back(id);record.target=id;
        }
        record.state=frontend_file_state::ready;return server_status::success;
    }
    project_configuration& cfg;operation_id op;diagnostic_collection& diagnostics;unsigned workers;
    std::size_t initial_files,initial_snapshots;bool committed=false;
    frontend_physical candidate;std::vector<std::filesystem::path> directories;
};
server_status prepare_frontend_physical(project_configuration& cfg,operation_id op,diagnostic_collection& diagnostics,frontend_physical& output,unsigned workers) {
    try {return frontend_builder(cfg,op,diagnostics,workers).run(output);}catch(...){return server_status::io_error;}
}
}
