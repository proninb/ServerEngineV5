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
