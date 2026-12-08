/* Ordered schema projection; no duplicate physical file identity here. */
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace cw::server {
enum class project_configuration_path_type : std::uint8_t { relative, absolute };
inline constexpr std::uint32_t no_project_node = 0xffffffffu;

// Parent and dependency are zero-based local indexes. A root/group has no
// dependency; leaves map to the existing schema dependency vector.
struct project_document_node final {
    std::uint32_t parent = no_project_node;
    std::uint32_t dependency = no_project_node;
    std::string name;
};
struct project_configuration_document final {
    std::vector<project_document_node> nodes;
};
}
