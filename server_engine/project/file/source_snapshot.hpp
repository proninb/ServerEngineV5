/* Fresh-PUBLISH immutable file acquisition; no BUILD/change-token state. */
#pragma once
#include <filesystem>
#include <string>
namespace cw::server {
enum class snapshot_result { acquired, missing, changed_during_read, failed, allocation_failed };
[[nodiscard]] snapshot_result read_source_snapshot(const std::filesystem::path&, std::string&) noexcept;
}
