#pragma once
// Cold audit: no mutable image and no execution/priority changes.
#include "binding_diagnostics20b4.hpp"
#include "binding_class_policy20b5.hpp"
#include <array>
#include <optional>
namespace cw::server::physical20b {
struct classified_binding {binding_class category;bool referent_known=false;U loser_referent=0,winner_referent=0;};
inline std::optional<U> static_referent(const plan& p,binding_occurrence occurrence){
    const auto& b=p.graph.at(occurrence.descriptor);
    if(!b.source.dereferences.empty())return std::nullopt;
    const auto offset=add(b.source_absolute?0:occurrence.origin,b.source.tail);
    check(offset<p.bytes,"audit static referent outside image");return offset;
}
inline std::optional<U> static_referent(const header_compilation& g,const plan& p,layout_compiler& lc,semantic_endpoint e){
    const auto slot=g.objects.find_object(e.object);check(slot&&slot<=p.objects.size(),"audit source object missing");
    const auto* object=g.objects.object(slot);check(object!=nullptr,"audit object missing");
    auto q=lower(g,lc,object->type,e.member);
    // graph_rule adds an implicit final dereference for reference-typed leaves.
    const auto* d=g.types.derived(unqual(g.types,q.type));
    if(!q.address.dereferences.empty()||(d&&ref(d->kind)))return std::nullopt;
    const auto offset=add(p.objects[slot-1].offset,q.address.tail);check(offset<p.bytes,"audit logical referent outside image");return offset;
}
inline classified_binding classify_warning(const header_compilation& g,const plan& p,layout_compiler& lc,const binding_warning& w){
    binding_facts f;f.early=w.early_overwrite;f.loser_explicit=w.loser.event!=UINT32_MAX;f.winner_explicit=w.winner.event!=UINT32_MAX;
    std::optional<U> a,b;
    if(w.logical){a=static_referent(g,p,lc,w.loser.source);b=static_referent(g,p,lc,w.winner.source);}
    else{const auto& x=p.graph.at(w.loser_occurrence.descriptor);const auto& y=p.graph.at(w.winner_occurrence.descriptor);f.loser_dynamic=x.dynamic!=0;f.winner_dynamic=y.dynamic!=0;a=static_referent(p,w.loser_occurrence);b=static_referent(p,w.winner_occurrence);}
    f.exact_static_referent=a&&b&&*a==*b;
    return {classify_binding(f),bool(a&&b),a.value_or(0),b.value_or(0)};
}
struct binding_classification {std::vector<classified_binding> records;std::array<std::size_t,static_cast<std::size_t>(binding_class::count)> counts{};std::size_t warnings=0,unknown_referents=0;};
inline binding_classification classify_warnings(const header_compilation& g,const plan& p,const std::vector<binding_warning>& raw){
    binding_classification out;out.records.reserve(raw.size());layout_compiler lc(g.types);
    for(const auto& w:raw){auto x=classify_warning(g,p,lc,w);++out.counts[static_cast<std::size_t>(x.category)];if(binding_is_warning(x.category))++out.warnings;if(!x.referent_known)++out.unknown_referents;out.records.push_back(x);}return out;
}
// The complete raw audit stays available; only actual warnings are sent to
// the existing warning + related-location note emitter. No changes to V4
// semantic diagnostics, which have a different contract.
inline void emit_classified_binding_warnings(const project_configuration& cfg,const std::vector<binding_warning>& raw,const binding_classification& c,operation_id op,diagnostic_collection& diagnostics){
    check(raw.size()==c.records.size(),"classification size mismatch");std::vector<binding_warning> filtered;filtered.reserve(c.warnings);std::vector<const char*> labels;labels.reserve(c.warnings);
    for(std::size_t i=0;i<raw.size();++i)if(binding_is_warning(c.records[i].category)){filtered.push_back(raw[i]);labels.push_back(binding_class_name(c.records[i].category));}
    emit_binding_warnings(cfg,filtered,op,diagnostics,labels);
}
}
