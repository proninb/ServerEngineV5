/* Native Header compiler. Grammar port from frozen V4 Header Parser V2.
 * Header and subsequent Source share the same Type/Object/WHO destinations.
 * Unsupported language branches
 * fail closed. A failed Header operation publishes no semantic model. */
#pragma once
#include "semantic_objects.hpp"
#include "semantic_input.hpp"
#include <memory>
#include <string>
#include <unordered_map>
namespace cw::server {
struct header_location final { file_id file; source_range range; };
enum class header_contribution_kind : std::uint8_t {declaration,definition,alias,object,dependency};
struct header_contribution final { identity_ref who; file_id root; header_location location; header_contribution_kind kind; };
struct header_warning final { header_location location; }; // duplicate identical using alias (2035)
// Only template bodies are retained; ordinary declarations remain streaming.
// Locations refer to the original Project file catalog, not replay storage.
struct header_template_token final {
    std::uint64_t bits=0;
    header_location location{};
    string_id identifier{};
    token_kind kind=token_kind::invalid;
    std::uint8_t numeric=0; // 0 invalid/not numeric, 1 integer, 2 real
    string_id literal{}; // interned spelling only for literal tokens
};
struct header_template_parameter final {string_id name;bool type=false;};
struct header_template_definition final {
    identity_ref who,scope;
    file_id root;
    string_id index_member{},index_parameter{};
    std::int64_t index_origin=0;
    std::vector<header_template_parameter> parameters;
    std::vector<header_template_token> tokens;
};
// Type-owned sparse construction program. Scalar instructions target a leaf.
// byte_array denotes COPY_BYTES: path targets a bounded char array, low is
// an offset into construction_bytes, operand is byte count, high is zero.
// Only decoded bytes (including NUL) are written; remaining elements are
// untouched. No per-instance storage or canonical object path is introduced.
struct header_path_instruction final {
    std::uint32_t path=0;
    semantic_value value;
    friend bool operator==(const header_path_instruction&,const header_path_instruction&)=default;
};
static_assert(sizeof(header_path_instruction)==20);
// Final binding rule: direct member or compact program path, no duplicate owner.
// Provenance is stored in a separate, owner-local parallel range.
struct header_binding_rule final {
    semantic_endpoint_ref target_path,referent_path;
    identity_ref static_referent;
    bool address=false;
};
static_assert(sizeof(header_binding_rule)==16);
struct header_execution_profile final {
    std::uint64_t type_commit_ns=0,override_commit_ns=0,binding_commit_ns=0,pending_ns=0;
    header_input_profile input;
    header_sample_counter parse_type,visible,constructor,record;
    std::uint64_t visible_probes=0,visible_index_probes=0,replay_tokens=0,member_names=0,record_index_grows=0;
    std::uint64_t record_scratch_frames=0,record_scratch_reuses=0,record_scratch_bytes=0;
};
class header_compilation final {
public:
    explicit header_compilation(semantic_program_mode mode=semantic_program_mode::direct):identities(strings),types(strings,identities),objects(types,identities,mode){}
    header_compilation(const header_compilation&)=delete;
    header_compilation& operator=(const header_compilation&)=delete;
    string_table strings;
    identity_space identities;
    prepared_types types;
    semantic_objects objects;
    // Derived using aliases keep WHO, but refer to an existing canonical expression.
    // Source must consult this same map; no second type definition is created.
    std::unordered_map<std::uint32_t,semantic_type_ref> derived_aliases;
    std::unordered_map<std::uint32_t,header_template_definition> templates;
    std::unordered_map<std::uint32_t,header_template_definition> specializations;
    std::uint64_t template_requests=0,template_replays=0,template_hits=0;
    std::uint64_t header_reuse_hits=0,header_reuse_captures=0,header_reuse_runs_skipped=0;
    // Only types with path overrides allocate a program. Local member defaults
    // remain in prepared_types::program; no duplicated per-instance values.
    std::unordered_map<std::uint32_t,std::vector<header_path_instruction>> path_programs;
    std::vector<std::uint8_t> construction_bytes;
    // Whole-program exact shape hits share selector ranges; values and roots
    // remain owner-local. Directory is parser scratch, not retained in G.
    std::uint64_t construction_shape_requests=0,construction_shape_hits=0,construction_shape_ops=0,construction_shared_words=0;
    std::uint64_t bulk_runs=0,bulk_values=0,bulk_fallback_records=0,bulk_expanded_prior=0;
    [[nodiscard]] std::span<const std::uint8_t> copy_bytes(const header_path_instruction& op) const noexcept {
        if(op.value.kind!=semantic_value_kind::byte_array||op.value.high||!op.value.operand||
           op.value.low>construction_bytes.size()||op.value.operand>construction_bytes.size()-op.value.low)return {};
        return std::span<const std::uint8_t>{construction_bytes}.subspan(op.value.low,op.value.operand);
    }
    [[nodiscard]] std::size_t construction_capacity_bytes() const noexcept {
        std::size_t result=construction_bytes.capacity();for(const auto& item:path_programs)result+=item.second.capacity()*sizeof(header_path_instruction);return result;
    }
    [[nodiscard]] std::span<const header_path_instruction> path_program(identity_ref id) const noexcept {
        const auto it=path_programs.find(id.value());
        return it==path_programs.end()?std::span<const header_path_instruction>{}:std::span<const header_path_instruction>{it->second};
    }
    std::unordered_map<std::uint32_t,std::vector<header_binding_rule>> binding_programs;
    std::unordered_map<std::uint32_t,std::vector<header_location>> binding_locations;
    std::uint64_t binding_direct=0,binding_deferred=0,binding_resolved_paths=0,binding_prepared_targets=0;
    std::size_t binding_selector_peak=0;
    std::uint64_t aggregate_prepared_values=0,string_batches=0,string_byte_values=0;
    [[nodiscard]] std::span<const header_location> binding_provenance(identity_ref id) const noexcept {
        const auto it=binding_locations.find(id.value());return it==binding_locations.end()?std::span<const header_location>{}:std::span<const header_location>{it->second};
    }
    [[nodiscard]] std::span<const header_binding_rule> binding_program(identity_ref id) const noexcept {
        const auto it=binding_programs.find(id.value());
        return it==binding_programs.end()?std::span<const header_binding_rule>{}:std::span<const header_binding_rule>{it->second};
    }
    std::vector<header_contribution> contributions;
    std::vector<header_warning> warnings;
    [[nodiscard]] semantic_type_ref alias(identity_ref id) const noexcept {
        const auto it=derived_aliases.find(id.value());return it==derived_aliases.end()?semantic_type_ref{}:it->second;
    }
};
// Requires successful contextual preparation and no outstanding borrowers of out.
// Releases the old Header result before compilation; failure leaves out empty.
// The full PP/semantic failure precedence and grammar are not yet qualified.
// Source roots are untouched; no Server lifecycle or artifact publication here.
[[nodiscard]] server_status compile_headers(const project_configuration&,const frontend_physical&,const frontend_contextual&,operation_id,diagnostic_collection&,std::unique_ptr<header_compilation>&,std::string* conflict_report=nullptr,semantic_program_mode mode=semantic_program_mode::direct,header_execution_profile* profile=nullptr);
}
