/* Fresh-PUBLISH canonical spelling arena; single writer, deterministic IDs.
 * Views into the arena must not survive insertion of a new spelling. */
#pragma once
#include "../../server_status.hpp"
#include "../../string_id.hpp"
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>
namespace cw::server {
[[nodiscard]] inline std::uint32_t canonical_spelling_hash(std::string_view value) noexcept {
    std::uint32_t hash = 2166136261u;
    for (unsigned char c : value) { hash ^= c; hash *= 16777619u; }
    return hash ? hash : 1u;
}
class string_table final {
public:
    string_table() = default;
    string_table(const string_table&) = delete;
    string_table& operator=(const string_table&) = delete;
    [[nodiscard]] server_status intern(std::string_view, string_id&) noexcept;
    // Trusted FNV-1a only. Full spelling equality is still required on collision.
    [[nodiscard]] server_status intern_prehashed(std::string_view, std::uint32_t, string_id&) noexcept;
    [[nodiscard]] string_id find(std::string_view) const noexcept;
    [[nodiscard]] string_id find_prehashed(std::string_view, std::uint32_t) const noexcept;
    [[nodiscard]] std::string_view get(string_id) const noexcept;
    [[nodiscard]] std::string_view spelling(std::uint32_t slot) const noexcept;
    [[nodiscard]] std::uint32_t persisted_encoding_hash(std::uint32_t slot) const noexcept;
    [[nodiscard]] bool contains(string_id id) const noexcept {return id && id.value() <= records.size();}
    [[nodiscard]] std::size_t size() const noexcept {return records.size();}
    [[nodiscard]] std::size_t byte_size() const noexcept {return bytes.size();}
    [[nodiscard]] std::size_t storage_bytes() const noexcept;
private:
    struct string_record {std::uint32_t offset, length, hash;};
    struct string_slot {std::uint32_t hash=0; string_id id;};
    static_assert(sizeof(string_record)==12 && sizeof(string_slot)==8);
    struct probe_result {string_id id; std::size_t position;};
    [[nodiscard]] probe_result probe(std::string_view, std::uint32_t) const noexcept;
    [[nodiscard]] bool grow_index() noexcept;
    std::vector<string_record> records;
    std::vector<char> bytes;
    std::vector<string_slot> index;
};
}
