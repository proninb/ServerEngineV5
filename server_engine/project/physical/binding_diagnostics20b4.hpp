#pragma once
// Cold consumer. Call only AFTER successful execution/publication, while G
// and the optional sparse journal still belong to the same project generation.
#include "structural_physical20b.hpp"
#include "../../diagnostics/compiler_diagnostics.hpp"
namespace cw::server::physical20b {
struct binding_site {header_location location{};file_id root{};semantic_endpoint target{},source{};identity_ref owner{},instance{};std::uint32_t event=UINT32_MAX,ordinal=0;};
struct binding_warning {bool logical=false;U physical_slot=0;binding_site loser,winner;binding_occurrence loser_occurrence{},winner_occurrence{};bool early_overwrite=false;};
inline binding_site source_site(const header_compilation& g,std::uint32_t event,semantic_endpoint source){
    const auto& w=g.source_writes.at(event);return {w.location,w.root,w.target,source,{},w.target.object,event,0};
}
inline binding_site occurrence_site(const header_compilation& g,const plan& p,binding_occurrence o){
    check(o.descriptor<p.provenance.size(),"diagnostic provenance not retained");const auto& provenance=p.provenance[o.descriptor];
    if(provenance.event!=UINT32_MAX){const auto& e=g.source_writes.at(provenance.event);const auto links=g.objects.explicit_links();check(e.link_slot&&e.link_slot<=links.size(),"diagnostic link slot");return source_site(g,provenance.event,links[e.link_slot-1].source);}
    const auto locations=g.binding_provenance(provenance.owner);check(provenance.ordinal<locations.size(),"missing Header binding location");
    const auto it=std::upper_bound(p.objects.begin(),p.objects.end(),o.origin,[](U v,const placement& x){return v<x.offset;});check(it!=p.objects.begin(),"diagnostic object origin");const auto slot=static_cast<std::uint32_t>(it-p.objects.begin());const auto* object=g.objects.object(slot);check(object!=nullptr,"diagnostic object missing");
    binding_site result;result.location=locations[provenance.ordinal];result.owner=provenance.owner;result.instance=object->who;result.ordinal=provenance.ordinal;
    // Header rule location is its physical file; the instance WHO identifies the
    // concrete occurrence. It may have originated in an included Header.
    result.root=result.location.file;
    if(!g.binding_object_priority.empty()){const auto rank=g.binding_object_priority.at(slot-1);const auto event=static_cast<std::uint32_t>(rank);if(event){check(event<=g.contributions.size(),"object contribution index");const auto c=g.contributions[event-1];check(c.who==object->who,"object contribution WHO");result.root=c.root;}}
    return result;
}
inline std::vector<binding_warning> collect_binding_warnings(const header_compilation& g,const plan& p,const binding_trace& trace){
    std::vector<binding_warning> result;
    if(!g.superseded_bindings.empty()){
        const auto links=g.objects.explicit_links();std::vector<std::uint32_t> effective(links.size(),UINT32_MAX);
        for(auto event:g.binding_events){const auto slot=g.source_writes.at(event).link_slot;check(slot&&slot<=effective.size(),"diagnostic effective slot");effective[slot-1]=event;}
        for(const auto& old:g.superseded_bindings){const auto slot=g.source_writes.at(old.event).link_slot;check(slot&&slot<=effective.size()&&effective[slot-1]!=UINT32_MAX,"diagnostic historical slot");result.push_back({true,0,source_site(g,old.event,old.source),source_site(g,effective[slot-1],links[slot-1].source)});}
    }
    // Journal entries are decisions, not warnings. Consolidate to the FINAL
    // winner for each physical slot, even if that winner replaced another winner.
    struct group{binding_occurrence winner;std::vector<binding_occurrence> losers,early_losers;};
    std::map<U,group> groups;
    for(const auto& c:trace.conflicts){auto& x=groups[c.target];x.winner=c.winner;if(std::find(x.losers.begin(),x.losers.end(),c.loser)==x.losers.end())x.losers.push_back(c.loser);if(c.early_overwrite)x.early_losers.push_back(c.loser);}
    for(const auto& [slot,x]:groups)for(auto loser:x.losers)if(loser!=x.winner)result.push_back({false,slot,occurrence_site(g,p,loser),occurrence_site(g,p,x.winner),loser,x.winner,std::find(x.early_losers.begin(),x.early_losers.end(),loser)!=x.early_losers.end()});
    return result;
}
inline void emit_binding_warnings(const project_configuration& cfg,const std::vector<binding_warning>& warnings,operation_id operation,diagnostic_collection& diagnostics,std::span<const char* const> categories={}){
    check(categories.empty()||categories.size()==warnings.size(),"classification labels mismatch");
    auto location=[&](const binding_site& site){const auto* f=cfg.find(site.location.file);check(f!=nullptr,"binding diagnostic file missing");const auto id=diagnostics.add_source(f->path,std::string(cfg.snapshot(site.location.file)));return diagnostics.locate(id,site.location.range.offset,site.location.range.length);};
    auto tree_path=[&](file_id id){const auto tree=cfg.tree();for(std::size_t i=0;i<tree.size();++i)if(tree[i].file==id){std::vector<std::string_view> names;for(auto k=static_cast<std::uint32_t>(i);k!=no_project_node;k=tree[k].parent)names.push_back(tree[k].name);std::string out;for(auto k=names.rbegin();k!=names.rend();++k){if(!out.empty())out+='/';out+=*k;}return out;}return std::string("file_id=")+std::to_string(id.value());};
    std::size_t warning_id=0;
    for(const auto& w:warnings){++warning_id;const auto detail=w.logical?"Conflicting logical Source bindings; project-tree winner":"Conflicting physical bindings; project-tree winner";
        auto winner=diagnostic(cw::server::diagnostics::project_duplicate_initialization,operation).location(location(w.winner)).detail(std::string(detail)+(categories.empty()?std::string{}:std::string("; category=")+categories[warning_id-1])+"; conflict="+std::to_string(warning_id)+"; tree="+tree_path(w.winner.root)+"; instance WHO="+std::to_string(w.winner.instance.value())).build();
        diagnostics.emit(std::move(winner));
        auto loser=diagnostic(cw::server::diagnostics::project_duplicate_initialization,operation).location(location(w.loser)).detail("Superseded binding; conflict="+std::to_string(warning_id)+"; tree="+tree_path(w.loser.root)+"; instance WHO="+std::to_string(w.loser.instance.value())).build();loser.severity=diagnostic_severity::note;diagnostics.emit(std::move(loser));
    }
}
}
