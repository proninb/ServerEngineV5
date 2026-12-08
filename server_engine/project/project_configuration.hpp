/* Fresh construction configuration. File identity, declaration tree and
 * runtime resource locators are separate. No Graph or BUILD state. */
#pragma once
#include "project_configuration_loader.hpp"
#include "file/file_id.hpp"
#include "../filesystem_path.hpp"
#include <memory>
#include <unordered_map>
#include <span>
#include <string_view>

namespace cw::server {
struct project_input_file final {
    std::filesystem::path path;
    file_kind kind = file_kind::project;
    std::uint32_t snapshot_slot = no_project_node;
};
struct project_tree_node final {
    std::uint32_t parent = no_project_node;
    file_id document;
    file_id file; // zero for group; root document and reference are separate nodes
    project_configuration_path_type path_type = project_configuration_path_type::relative;
    std::string name;
};
struct project_input_edge final { file_id from; file_id to; };
struct project_assign_record final {
    file_id file;
    std::uint32_t source_offset, source_length, target_offset, target_length;
};
class project_configuration final {
public:
    project_configuration() = default;
    project_configuration(const project_configuration&) = delete;
    project_configuration& operator=(const project_configuration&) = delete;
    project_configuration(project_configuration&&) = default;
    project_configuration& operator=(project_configuration&&) = default;
    [[nodiscard]] std::span<const project_input_file> files() const noexcept { return catalog; }
    [[nodiscard]] std::span<const project_tree_node> tree() const noexcept { return nodes; }
    [[nodiscard]] std::span<const project_input_edge> edges() const noexcept { return relations; }
    [[nodiscard]] std::span<const file_id> headers() const noexcept { return header_roots; }
    [[nodiscard]] std::span<const file_id> sources() const noexcept { return source_roots; }
    [[nodiscard]] std::span<const file_id> assigns() const noexcept { return assign_roots; }
    [[nodiscard]] const preprocessor_configuration& preprocessor() const noexcept { return pp; }
    [[nodiscard]] const project_runtime_configuration& runtime_locators() const noexcept { return runtime; }
    [[nodiscard]] const project_input_file* find(file_id id) const noexcept {
        return id && id.value() <= catalog.size() ? &catalog[id.value()-1] : nullptr;
    }
    [[nodiscard]] std::span<const project_assign_record> assign_records() const noexcept { return records; }
    [[nodiscard]] std::string_view snapshot(file_id id) const noexcept;
    [[nodiscard]] std::string_view assign_source(const project_assign_record&) const noexcept;
    [[nodiscard]] std::string_view assign_target(const project_assign_record&) const noexcept;
    [[nodiscard]] bool assigns_prepared() const noexcept { return prepared; }
private:
    // One operation-local physical catalog and path index, extended by frontend.
    std::vector<project_input_file> catalog;
    std::unordered_map<filesystem_path_key,file_id,filesystem_path_key_hash> lookup;
    // One immutable snapshot object per acquired file. Views remain valid when
    // the slot vector grows; moving the configuration transfers ownership.
    std::vector<std::unique_ptr<const std::string>> snapshots;
    bool frontend_prepared = false;
    bool contextual_prepared = false;
    std::vector<project_tree_node> nodes;
    std::vector<project_input_edge> relations;
    std::vector<file_id> header_roots, source_roots, assign_roots;
    preprocessor_configuration pp;
    project_runtime_configuration runtime;
    std::vector<project_assign_record> records;
    bool prepared = false;
    friend class project_composer;
    friend class frontend_builder;
    friend class contextual_builder;
    friend server_status prepare_project_assigns(project_configuration&, operation_id, diagnostic_collection&);
};
// Composes without reading Header/Source/Assign bodies or loading Tasks/IC.
// Output is replaced only on success. Header/Source passes run separately.
[[nodiscard]] server_status compose_project_configuration(const std::filesystem::path&, operation_id,
    diagnostic_collection&, project_configuration&);
// Call after successful lexical preparation, matching V4 error precedence.
// Assign text is stored once; records are ranges into that immutable snapshot.
[[nodiscard]] server_status prepare_project_assigns(project_configuration&, operation_id, diagnostic_collection&);
}
