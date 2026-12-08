/* Experimental vertical compiler slice: Header programs + ordered Source.
 * No dense Graph, ABI or persistent artifact dependency. Not full grammar. */
#pragma once
#include "identity.hpp"
#include "../frontend/frontend_contextual.hpp"
#include <memory>
#include <vector>
#include <span>
namespace cw::server {
enum class slice_mode : std::uint8_t { direct, structural, structural_reuse };
enum class slice_scalar : std::uint8_t { integer, real };
struct slice_location {file_id file; source_range range;};
struct slice_member {string_id name; std::uint32_t owner; slice_scalar scalar; bool reference; slice_location where;};
// A relative rule is a type program instruction; no object identity here.
struct slice_rule {std::uint32_t target, referent; std::uint64_t bits; slice_location where;};
struct slice_type {identity_ref who; std::uint32_t base; std::vector<std::uint32_t> members; std::vector<slice_rule> program; slice_location where;};
struct slice_object {identity_ref who; std::uint32_t type; slice_location where;};
// 1-based object/member indices. source_object==0 denotes a scalar value.
struct slice_operation {std::uint32_t object, member, source_object, source_member; std::uint64_t bits; slice_location where;};
struct slice_metrics {std::uint64_t token_decodes=0, string_interns=0, type_lookups=0, type_hits=0, member_lookups=0, member_hits=0, dense_operations=0, explicit_operations=0, prepared_rules=0; double header_ms=0, source_ms=0;};
class header_source_slice final {
public:
    explicit header_source_slice(slice_mode mode): identities(strings), mode(mode) {}
    header_source_slice(const header_source_slice&)=delete;
    header_source_slice& operator=(const header_source_slice&)=delete;
    string_table strings;
    identity_space identities;
    slice_mode mode;
    std::vector<slice_type> types;
    std::vector<slice_member> members;
    std::vector<slice_object> objects;
    // Direct reference arm only; structural arms retain explicit overrides.
    std::vector<slice_operation> dense, exceptions;
    slice_metrics metrics;
};
// The supplied contextual projection has already succeeded. Full parser/PP
// error precedence is outside this slice. Output remains unchanged on failure.
[[nodiscard]] server_status compile_header_source_slice(const project_configuration&,const frontend_physical&,const frontend_contextual&,operation_id,diagnostic_collection&,slice_mode,std::unique_ptr<header_source_slice>&);
// Validation / consumer boundary: materializes effective operations only on
// explicit request. Never invoked by the structural compiler itself.
[[nodiscard]] std::vector<slice_operation> expand_slice_operations(const header_source_slice&);
}
