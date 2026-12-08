/* Native Header compiler. Grammar port from frozen V4 Header Parser V2.
 * Header and subsequent Source share the same Type/Object/WHO destinations.
 * This milestone supports declaration grammar; unsupported language branches
 * fail closed. A failed Header operation publishes no semantic model. */
#pragma once
#include "semantic_objects.hpp"
#include "semantic_input.hpp"
#include <memory>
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
};
struct header_template_parameter final {string_id name;bool type=false;};
struct header_template_definition final {
    identity_ref who,scope;
    file_id root;
    std::vector<header_template_parameter> parameters;
    std::vector<header_template_token> tokens;
};
// Sparse scalar overrides of nested/inherited fields, owned by a type, not an object.
// Path IDs refer to the existing shared semantic_objects typed path arena.
struct header_path_instruction final {
    std::uint32_t path=0;
    semantic_value value;
    friend bool operator==(const header_path_instruction&,const header_path_instruction&)=default;
};
static_assert(sizeof(header_path_instruction)==20);
class header_compilation final {
public:
    header_compilation():identities(strings),types(strings,identities),objects(types,identities){}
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
    // Only types with path overrides allocate a program. Local member defaults
    // remain in prepared_types::program; no duplicated per-instance values.
    std::unordered_map<std::uint32_t,std::vector<header_path_instruction>> path_programs;
    [[nodiscard]] std::span<const header_path_instruction> path_program(identity_ref id) const noexcept {
        const auto it=path_programs.find(id.value());
        return it==path_programs.end()?std::span<const header_path_instruction>{}:std::span<const header_path_instruction>{it->second};
    }
    std::vector<header_contribution> contributions;
    std::vector<header_warning> warnings;
    [[nodiscard]] semantic_type_ref alias(identity_ref id) const noexcept {
        const auto it=derived_aliases.find(id.value());return it==derived_aliases.end()?semantic_type_ref{}:it->second;
    }
};
// Requires successful contextual preparation. The full PP/semantic failure
// precedence and full grammar are not yet qualified. Source roots are untouched.
[[nodiscard]] server_status compile_headers(const project_configuration&,const frontend_physical&,const frontend_contextual&,operation_id,diagnostic_collection&,std::unique_ptr<header_compilation>&);
}
