#include "frontend_contextual.hpp"
#include "../../diagnostics/compiler_diagnostics.hpp"
#include <algorithm>
#include <chrono>
#include <limits>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <utility>
namespace cw::server {
namespace {
using clock_type=std::chrono::steady_clock;
double ms(clock_type::time_point t){return std::chrono::duration<double,std::milli>(clock_type::now()-t).count();}
std::uint32_t narrow(std::size_t n){if(n>=no_project_node)throw std::length_error("frontend index overflow");return static_cast<std::uint32_t>(n);}
source_range range(physical_token t){return {t.offset,t.length};}
std::string_view text(std::string_view bytes,physical_token t){if(t.offset>bytes.size()||t.length>bytes.size()-t.offset)throw std::runtime_error("invalid physical source range");return bytes.substr(t.offset,t.length);}
struct binding {std::string_view replacement;file_id file;source_range definition;};
struct conditional {file_id file;source_range source;bool parent,condition,active,else_seen=false;};
}
class contextual_builder final {
public:
    contextual_builder(project_configuration& c,const frontend_physical& p,operation_id o,diagnostic_collection& d):cfg(c),physical(p),op(o),diagnostics(d){}
    server_status run(frontend_contextual& out){
        if(!cfg.frontend_prepared||cfg.contextual_prepared)return server_status::project_configuration_invalid;
        const auto start=clock_type::now();
        candidate.root_list.reserve(cfg.headers().size()+cfg.sources().size());
        for(auto root:cfg.headers()){
            macros.clear();once.clear();conditions.clear();
            auto r=begin(root);
            for(const auto& p:cfg.preprocessor().predefines){
                if(!define(p.name,{p.replacement,{},{} }))return fail(root,{},"Preprocessor configuration could not be initialized");
            }
            auto status=header(root,no_project_node,{},0);
            if(!succeeded(status))return status;
            finish(r);
        }
        candidate.profile.header_ms=ms(start);
        const auto source_start=clock_type::now();
        for(auto root:cfg.sources()){
            auto r=begin(root);const auto* f=physical.find(root);
            if(!f||f->state!=frontend_file_state::ready||f->tokens.file()!=root)return fail(root,{},"Semantic frontend root does not match its syntax domain",compiler_failure_kind::lexical);
            if(!f->tokens.directives().empty()){
                auto a=f->tokens.directives().front();std::size_t w=a.word_offset;auto b=a.source_base;physical_token t;
                if(!decode_physical_token(f->tokens.words(),w,b,t))return server_status::project_artifact_invalid;
                return fail(root,range(t),"C++ preprocessing directives are not supported in Source inputs",compiler_failure_kind::lexical);
            }
            auto occurrence=enter(root,no_project_node,{});
            emit(occurrence,0,f->tokens.word_count(),0);finish(r);
        }
        candidate.profile.source_ms=ms(source_start);
        // Existing Project document edges cannot alias Header -> Header edges.
        // Build all new edges first and publish once; reserve before mutation.
        if(edges.size()>cfg.relations.max_size()-cfg.relations.size())return server_status::io_error;
        cfg.relations.reserve(cfg.relations.size()+edges.size());
        cfg.relations.insert(cfg.relations.end(),edges.begin(),edges.end());
        candidate.profile.unique_edges=edges.size();candidate.profile.runs=candidate.run_list.size();candidate.profile.total_ms=ms(start);
        out=std::move(candidate);cfg.contextual_prepared=true;
        return server_status::success;
    }
private:
    frontend_root begin(file_id f){return {f,narrow(candidate.run_list.size()),0,narrow(candidate.occurrence_list.size()),0};}
    void finish(frontend_root r){r.run_count=narrow(candidate.run_list.size()-r.first_run);r.occurrence_count=narrow(candidate.occurrence_list.size()-r.first_occurrence);candidate.root_list.push_back(r);}
    std::uint32_t enter(file_id f,std::uint32_t parent,source_range site){auto n=narrow(candidate.occurrence_list.size());candidate.occurrence_list.push_back({f,parent,site});return n;}
    void event(frontend_reuse_kind kind,std::uint32_t occurrence,std::uint32_t value=0){
        candidate.event_list.push_back({narrow(candidate.run_list.size()),occurrence,value,kind});
    }
    bool active()const{return conditions.empty()||conditions.back().active;}
    bool define(std::string_view name,binding b){auto [it,inserted]=macros.emplace(name,b);return inserted||it->second.replacement==b.replacement;}
    server_status fail(file_id file,source_range loc,std::string_view detail,compiler_failure_kind kind=compiler_failure_kind::preprocessing,server_status status=server_status::project_configuration_invalid){
        const auto* f=cfg.find(file);if(f){
            // Only on failed preparation: retain original diagnostic snapshot
            // independently of the construction lifetime, as existing API owns it.
            auto id=diagnostics.add_source(f->path,std::string(cfg.snapshot(file)));
            emit_compiler_failure(diagnostics,op,kind,diagnostics.locate(id,loc.offset,loc.length),detail);
        }else emit_compiler_failure(diagnostics,op,kind,{},detail);
        return status;
    }
    void emit(std::uint32_t occ,std::size_t begin,std::size_t end,std::uint32_t base,std::uint32_t sub=no_project_node){
        if(begin==end)return;
        auto& runs=candidate.run_list;
        if(sub==no_project_node&&!runs.empty()&&runs.back().occurrence==occ&&runs.back().substitution==no_project_node&&runs.back().end==begin){runs.back().end=narrow(end);return;}
        runs.push_back({occ,narrow(begin),narrow(end),base,sub});
    }
    // Floyd's cycle-entry contract of V4 preprocessor::expand. No per-token
    // visited allocation. Empty replacement elides, a cycle yields its entry.
    std::string_view expand(std::string_view original,binding& origin) const{
        auto next=[&](std::string_view s)->const binding*{auto i=macros.find(s);return i==macros.end()?nullptr:&i->second;};
        auto slow=original,fast=original;
        for(;;){
            auto p=next(slow);if(!p||p->replacement.empty())break;slow=p->replacement;
            p=next(fast);if(!p||p->replacement.empty())break;fast=p->replacement;
            p=next(fast);if(!p||p->replacement.empty())break;fast=p->replacement;
            if(slow==fast){auto entry=original;while(entry!=slow){entry=next(entry)->replacement;slow=next(slow)->replacement;}
                // Locate the first transition to the final effective spelling.
                for(auto s=original;s!=entry;){auto b=next(s);origin=*b;s=b->replacement;}return entry;}
        }
        auto s=original;for(;;){auto p=next(s);if(!p)return s;origin=*p;s=p->replacement;if(s.empty())return s;}
    }
    server_status ordinary(file_id file,std::uint32_t occurrence,std::span<const std::uint32_t> words,std::string_view bytes,std::size_t from,std::size_t to,std::uint32_t base){
        if(!active()||from==to)return server_status::success;
        if(macros.empty()){emit(occurrence,from,to,base);return server_status::success;}
        auto w=from;
        while(w<to){auto start=w;auto before=base;physical_token t;if(!decode_physical_token(words,w,base,t)||w>to)return server_status::project_artifact_invalid;
            if(t.kind==token_kind::identifier){auto raw=text(bytes,t);if(macros.contains(raw)){
                binding origin{};auto effective=expand(raw,origin);
                if(effective.empty()){++candidate.profile.elided;continue;}
                if(effective!=raw){auto i=narrow(candidate.substitution_list.size());candidate.substitution_list.push_back({effective,origin.file,origin.definition});emit(occurrence,start,w,before,i);++candidate.profile.replaced;continue;}
            }}
            emit(occurrence,start,w,before);
        }
        (void)file;return server_status::success;
    }
    server_status header(file_id file,std::uint32_t parent,source_range site,unsigned depth){
        if(depth>=256)return fail(file,{},"Header preprocessing include nesting exceeds supported depth");
        const auto* f=physical.find(file);if(!f||f->state!=frontend_file_state::ready||f->tokens.file()!=file)return fail(file,{},"Prepared Header input is unavailable");
        const auto occurrence=enter(file,parent,site);
        candidate.occurrence_list[occurrence].first_event=narrow(candidate.event_list.size());
        event(frontend_reuse_kind::begin,occurrence,macros.empty()?1u:0u);
        bool pragma_once=false;
        const auto floor=conditions.size();auto words=f->tokens.words();auto bytes=cfg.snapshot(file);
        std::size_t w=0,include_index=0;std::uint32_t base=0;
        for(auto a:f->tokens.directives()){
            if(a.word_offset<w||a.word_offset>=words.size())return server_status::project_artifact_invalid;
            auto status=ordinary(file,occurrence,words,bytes,w,a.word_offset,base);if(!succeeded(status))return status;
            w=a.word_offset;base=a.source_base;physical_token directive,t;
            if(!decode_physical_token(words,w,base,directive))return server_status::project_artifact_invalid;
            physical_token args[2]{};std::size_t count=0;
            for(;;){if(!decode_physical_token(words,w,base,t))return server_status::project_artifact_invalid;if(t.kind==token_kind::pp_end)break;if(count<2)args[count]=t;++count;}
            const auto src=range(directive);auto bad=[&](std::string_view detail){return fail(file,src,detail);};
            const bool identifier=count==1&&args[0].kind==token_kind::identifier;
            switch(directive.kind){
            case token_kind::pp_define:
                if(count==0)return bad("Define directive requires an identifier");
                if(count>2||args[0].kind!=token_kind::identifier||(count==2&&args[1].kind!=token_kind::identifier))return bad("Only object-like identifier macro definitions are supported");
                if(active()){
                    event(frontend_reuse_kind::macro_write,occurrence);
                    if(!define(text(bytes,args[0]),{count==2?text(bytes,args[1]):std::string_view{},file,count==2?range(args[1]):range(args[0])}))return bad("Macro definition conflicts with existing preprocessing state");
                }
                break;
            case token_kind::pp_undef:
                if(!identifier)return bad("Undef directive requires exactly one identifier");
                if(active())macros.erase(text(bytes,args[0]));
                break;
            case token_kind::pp_ifdef:case token_kind::pp_ifndef:{
                if(!identifier)return bad("Conditional directive requires exactly one identifier");
                if(conditions.size()>=256)return bad("Conditional preprocessing nesting exceeds supported depth");
                const bool p=active();bool c=false;if(p){c=macros.contains(text(bytes,args[0]));if(directive.kind==token_kind::pp_ifndef)c=!c;}
                conditions.push_back({file,src,p,c,p&&c});break;}
            case token_kind::pp_else:
                if(count)return bad("Else directive accepts no operands");
                if(conditions.size()<=floor||conditions.back().file!=file)return bad("Else directive has no matching conditional");
                if(conditions.back().else_seen)return bad("Conditional preprocessing group has multiple else branches");
                conditions.back().else_seen=true;conditions.back().active=conditions.back().parent&&!conditions.back().condition;break;
            case token_kind::pp_endif:
                if(count)return bad("Endif directive accepts no operands");
                if(conditions.size()<=floor||conditions.back().file!=file)return bad("Endif directive has no matching conditional");
                conditions.pop_back();break;
            case token_kind::pp_include:{
                const auto index=include_index++;if(!active())break;
                if(index>=f->includes.size())return bad("Prepared include ordinal does not match lexical input");
                const auto& item=f->includes[index];const auto state=physical.effective_state(item);
                if(state!=frontend_file_state::ready){
                    const char* detail=state==frontend_file_state::missing?"Active included Header is missing":state==frontend_file_state::io_error?"Active included Header could not be read":state==frontend_file_state::lexical_error?"Active included Header has invalid lexical input":"Active include is not a supported direct include";
                    return fail(file,item.locator,detail,compiler_failure_kind::preprocessing,state==frontend_file_state::io_error?server_status::io_error:server_status::project_configuration_invalid);
                }
                if(!item.target||!physical.find(item.target))return fail(file,item.locator,"Prepared active include target is unavailable");
                ++candidate.profile.active_includes;
                const auto key=(std::uint64_t{file.value()}<<32)|item.target.value();if(edge_set.insert(key).second)edges.push_back({file,item.target});
                event(frontend_reuse_kind::include,occurrence,item.target.value());
                if(!once.contains(item.target.value())){status=header(item.target,occurrence,item.locator,depth+1);if(!succeeded(status))return status;}break;}
            case token_kind::pp_pragma:
                if(active()){if(!identifier||text(bytes,args[0])!="once")return bad("Only #pragma once is supported");once.insert(file.value());pragma_once=true;}break;
            case token_kind::pp_if:case token_kind::pp_elif:return bad("#if/#elif are not supported by the restricted preprocessor");
            case token_kind::pp_line:case token_kind::pp_error:case token_kind::pp_unknown:
                if(active())return bad("Preprocessing directive is not supported");
                break;
            default:return server_status::project_artifact_invalid;
            }
        }
        auto status=ordinary(file,occurrence,words,bytes,w,words.size(),base);if(!succeeded(status))return status;
        if(conditions.size()!=floor)return fail(file,conditions.size()>floor?conditions.back().source:source_range{},"Conditional preprocessing group is not closed");
        candidate.occurrence_list[occurrence].end_event=narrow(candidate.event_list.size());
        event(frontend_reuse_kind::end,occurrence,pragma_once&&macros.empty()?1u:0u);
        return server_status::success;
    }
    project_configuration& cfg;const frontend_physical& physical;operation_id op;diagnostic_collection& diagnostics;
    frontend_contextual candidate;std::unordered_map<std::string_view,binding> macros;std::unordered_set<std::uint32_t> once;std::vector<conditional> conditions;
    std::unordered_set<std::uint64_t> edge_set;std::vector<project_input_edge> edges;
};
server_status prepare_frontend_contextual(project_configuration& cfg,const frontend_physical& p,operation_id op,diagnostic_collection& d,frontend_contextual& out){try{return contextual_builder(cfg,p,op,d).run(out);}catch(...){return server_status::io_error;}}
frontend_token_cursor::frontend_token_cursor(const project_configuration& c,const frontend_physical& p,const frontend_contextual& f,const frontend_root& r) noexcept:cfg(c),physical(p),contextual(f),run(r.first_run),stop(std::size_t{r.first_run}+r.run_count){
    if(stop>f.runs().size())good=false;
    if(r.first_occurrence<f.occurrences().size()){
        const auto& occurrence=f.occurrences()[r.first_occurrence];
        if(occurrence.first_event!=no_project_node){
            event=occurrence.first_event;event_stop=std::size_t{occurrence.end_event}+1;
            if(event>=event_stop||event_stop>f.reuse_events().size())good=false;
        }
    }
}
bool frontend_token_cursor::dispatch_events() noexcept {
    if(!reuse)return true;
    const auto events=contextual.reuse_events();
    while(event<event_stop&&events[event].run<=run){
        const auto& e=events[event];if(e.run!=run){good=false;return false;}
        bool skipped=false;event_status=reuse(reuse_context,e,skipped);
        if(!succeeded(event_status)){good=false;return false;}
        if(!skipped){++event;continue;}
        if(e.kind!=frontend_reuse_kind::begin||e.occurrence>=contextual.occurrences().size()){good=false;return false;}
        const auto end=contextual.occurrences()[e.occurrence].end_event;
        if(end<=event||end>=event_stop||events[end].kind!=frontend_reuse_kind::end||events[end].occurrence!=e.occurrence||events[end].run<run||events[end].run>stop){good=false;return false;}
        run=events[end].run;event=std::size_t{end}+1;started=false;
    }
    return true;
}
bool frontend_token_cursor::next_slow(frontend_semantic_token& out) noexcept{
    // Every successful read overwrites the entire token. EOF/failure clears it.
    if(!good){out={};return false;}
    for(;;){
        if(!started){
            if(!dispatch_events()){out={};return false;}
            if(run>=stop)break;
            const auto& r=contextual.runs()[run];
            if(r.occurrence>=contextual.occurrences().size()){good=false;break;}
            run_file=contextual.occurrences()[r.occurrence].file;
            const auto* f=physical.find(run_file);
            if(!f||r.end>f->tokens.words().size()||r.begin>=r.end){good=false;break;}
            run_words=f->tokens.words().first(r.end);run_bytes=cfg.snapshot(run_file);
            run_occurrence=r.occurrence;run_end=r.end;word=r.begin;base=r.source_base;
            substituted=r.substitution!=no_project_node;
            if(substituted){if(r.substitution>=contextual.substitutions().size()){good=false;break;}
                run_replacement=contextual.substitutions()[r.substitution].spelling;}
            started=true;
        }
        if(word==run_end){++run;started=false;continue;}
        physical_token t;
        if(!decode_physical_token(run_words,word,base,t)||t.offset>run_bytes.size()||t.length>run_bytes.size()-t.offset){good=false;break;}
        const auto raw=run_bytes.substr(t.offset,t.length);
        if(substituted&&(t.kind!=token_kind::identifier||word!=run_end)){good=false;break;}
        out={run_file,run_occurrence,t,raw,t.kind==token_kind::identifier?(substituted?run_replacement:raw):std::string_view{}};
        return true;
    }
    out={};return false;
}
}
