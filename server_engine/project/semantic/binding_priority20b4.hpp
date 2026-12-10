#pragma once
// Priority is independent of physical file registration and parser scheduling.
// Keep existing parser order; select effective Source bindings after all roots.
#include "header_compiler.hpp"
#include "../project_configuration.hpp"
#include <algorithm>
#include <limits>
#include <map>
#include <stdexcept>
#include <vector>
namespace cw::server::binding20b4 {
inline void require(bool b,const char* message){if(!b)throw std::logic_error(message);}
// Project composer appends nested documents after siblings. The parent links,
// not the flat array order or file_id, define a left-to-right preorder.
inline std::vector<file_id> source_order(const project_configuration& cfg){
    const auto tree=cfg.tree();require(!tree.empty()&&tree.size()<UINT32_MAX,"invalid project tree");
    constexpr auto nil=UINT32_MAX;
    std::vector<std::uint32_t> first(tree.size(),nil),next(tree.size(),nil);
    require(tree[0].parent==no_project_node,"invalid project root");
    for(std::size_t i=tree.size();i-->1;){const auto p=tree[i].parent;require(p<i,"invalid tree parent");next[i]=first[p];first[p]=static_cast<std::uint32_t>(i);}
    std::vector<file_id> order;order.reserve(cfg.sources().size());
    std::vector<bool> seen(cfg.files().size()+1,false);
    for(std::uint32_t i=0;i!=nil;){const auto f=tree[i].file;if(f){const auto* entry=cfg.find(f);require(entry!=nullptr,"invalid tree file");if(entry->kind==file_kind::source){require(!seen[f.value()],"duplicate source tree occurrence");seen[f.value()]=true;order.push_back(f);}}
        if(first[i]!=nil){i=first[i];continue;}
        while(i!=0&&next[i]==nil)i=tree[i].parent;
        i=i==0?nil:next[i];
    }
    require(order.size()==cfg.sources().size(),"source tree coverage mismatch");for(auto f:cfg.sources())require(f&&f.value()<seen.size()&&seen[f.value()],"source root missing from tree");return order;
}
// Entries in superseded_bindings initially identify the replacing event.
// Convert them to the original event, so losing sources and provenance survive.
// Binding order contains one original event per effective semantic slot, in
// project preorder and statement order. No implicit instance records.
inline void finalize(header_compilation& g,const project_configuration& cfg){
    const auto roots=source_order(cfg);const auto n=g.objects.explicit_links().size();
    // For type-owned deferred rules, instance priority comes from the owning
    // object's declaration in the same tree, not from its physical offset.
    std::vector<std::uint32_t> root_rank(cfg.files().size()+1,0);
    for(std::uint32_t i=0;i<roots.size();++i)root_rank[roots[i].value()]=i+1;
    require(g.contributions.size()<UINT32_MAX,"object priority event overflow");
    g.binding_object_priority.resize(g.objects.object_count(),0);
    std::uint32_t ordinal=0;
    for(const auto c:g.contributions){++ordinal;if(c.kind!=header_contribution_kind::object||!c.root||c.root.value()>=root_rank.size()||!root_rank[c.root.value()])continue;
        const auto slot=g.objects.find_object(c.who);require(slot&&slot<=g.binding_object_priority.size(),"object priority WHO missing");
        g.binding_object_priority[slot-1]=(std::uint64_t(root_rank[c.root.value()])<<32)|ordinal;
    }

    require(n<UINT32_MAX&&g.source_writes.size()<UINT32_MAX,"binding priority index overflow");
    constexpr auto nil=UINT32_MAX;
    std::vector<std::uint32_t> last(n,nil),winner(n,nil);
    std::vector<std::pair<std::uint32_t,std::uint32_t>> ranges(cfg.files().size()+1,{nil,nil});
    std::size_t history=0;
    for(std::uint32_t i=0;i<g.source_writes.size();++i){const auto& event=g.source_writes[i];const auto root=event.root.value();require(root&&root<ranges.size(),"invalid source provenance root");auto& r=ranges[root];if(r.first==nil)r.first=i;else require(r.second==i,"noncontiguous source events");r.second=i+1;
        if(!event.link_slot)continue;
        require(event.link_slot<=n,"invalid binding slot");auto& previous=last[event.link_slot-1];
        require(event.replaced==(previous!=nil),"binding replacement provenance mismatch");
        if(event.replaced){require(history<g.superseded_bindings.size()&&g.superseded_bindings[history].event==i,"missing previous binding source");g.superseded_bindings[history++].event=previous;}
        previous=i;
    }
    require(history==g.superseded_bindings.size(),"extra superseded bindings");
    std::sort(g.superseded_bindings.begin(),g.superseded_bindings.end(),[](const auto& a,const auto& b){return a.event<b.event;});
    // Reverse project order gives the winning event in one linear pass, even
    // for repeated writes whose stable link slots are in first-write order.
    g.binding_events.reserve(n);
    for(auto root=roots.rbegin();root!=roots.rend();++root){const auto r=ranges[root->value()];if(r.first==nil)continue;for(auto i=r.second;i-->r.first;){const auto slot=g.source_writes[i].link_slot;if(!slot)continue;auto& w=winner[slot-1];if(w==nil){w=i;g.binding_events.push_back(i);}}}
    require(g.binding_events.size()==n,"binding provenance incomplete");std::reverse(g.binding_events.begin(),g.binding_events.end());
    // Only slots where tree order differs from parse order need a second bind.
    std::vector<source_binding_history> displaced;
    for(std::size_t slot=0;slot<n;++slot){const auto event=winner[slot];if(event==last[slot])continue;
        const auto it=std::lower_bound(g.superseded_bindings.begin(),g.superseded_bindings.end(),event,[](const auto& h,std::uint32_t e){return h.event<e;});
        require(it!=g.superseded_bindings.end()&&it->event==event,"missing winning historical binding");
        displaced.push_back({last[slot],g.objects.explicit_links()[slot].source});
        std::uint32_t actual=0;bool replaced=false;const auto target=g.source_writes[event].target;
        require(succeeded(g.objects.bind(it->source,target,actual,replaced))&&replaced&&actual==slot+1,"cannot select project-tree binding");
    }
    // History means non-effective events after priority selection, not simply
    // the writes displaced by the parser. Keep one entry for every loser.
    std::erase_if(g.superseded_bindings,[&](const auto& h){return winner[g.source_writes[h.event].link_slot-1]==h.event;});
    g.superseded_bindings.insert(g.superseded_bindings.end(),displaced.begin(),displaced.end());
    std::sort(g.superseded_bindings.begin(),g.superseded_bindings.end(),[](const auto& a,const auto& b){return a.event<b.event;});
}
}
