#pragma once
#include <cstdint>
namespace cw::server::physical20b {
// A classification is a diagnostic policy, not an execution decision.
enum class binding_class : std::uint8_t { normal_override, redundant, explicit_conflict, dynamic_alias, structural_conflict, early_overwrite, count };
struct binding_facts {bool early=false,loser_explicit=false,winner_explicit=false,loser_dynamic=false,winner_dynamic=false,exact_static_referent=false;};
constexpr binding_class classify_binding(binding_facts f) noexcept {
    if(f.early)return binding_class::early_overwrite;
    if(f.exact_static_referent)return binding_class::redundant;
    // Only a direct type-owned rule displaced by explicit Source is normal.
    // A deferred structural rule can be a separate writer, not a default.
    if(!f.loser_explicit&&f.winner_explicit&&!f.loser_dynamic&&!f.winner_dynamic)return binding_class::normal_override;
    if(f.loser_dynamic||f.winner_dynamic)return binding_class::dynamic_alias;
    if(f.loser_explicit&&f.winner_explicit)return binding_class::explicit_conflict;
    return binding_class::structural_conflict;
}
constexpr bool binding_is_warning(binding_class c) noexcept {return c!=binding_class::normal_override&&c!=binding_class::redundant;}
constexpr const char* binding_class_name(binding_class c) noexcept {
    switch(c){case binding_class::normal_override:return "normal_override";case binding_class::redundant:return "redundant";case binding_class::explicit_conflict:return "explicit_conflict";case binding_class::dynamic_alias:return "dynamic_alias";case binding_class::structural_conflict:return "structural_conflict";case binding_class::early_overwrite:return "early_overwrite";default:return "invalid";}
}
}
