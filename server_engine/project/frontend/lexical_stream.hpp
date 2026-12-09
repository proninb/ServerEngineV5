/* Immutable per-file lexical words; one physical file_id, no semantic state. */
#pragma once
#include "lexical_token.hpp"
#include "../file/file_id.hpp"
#include "../../server_status.hpp"
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>
namespace cw::server {
struct lexical_directive_anchor final { std::uint32_t word_offset, source_base; };
struct physical_token final { token_kind kind = token_kind::invalid; std::uint32_t offset = 0, length = 0; };
static_assert(sizeof(lexical_directive_anchor)==8);
class lexical_stream final {
public:
    lexical_stream() = default;
    lexical_stream(const lexical_stream&) = delete;
    lexical_stream& operator=(const lexical_stream&) = delete;
    lexical_stream(lexical_stream&&) noexcept = default;
    lexical_stream& operator=(lexical_stream&&) noexcept = default;
    [[nodiscard]] server_status reset(file_id, std::size_t) noexcept;
    [[nodiscard]] server_status append(token_kind, std::uint32_t offset, std::uint32_t length, std::uint32_t hash=0) noexcept;
    [[nodiscard]] file_id file() const noexcept { return source_file; }
    [[nodiscard]] std::span<const std::uint32_t> words() const noexcept { return values; }
    [[nodiscard]] std::span<const lexical_directive_anchor> directives() const noexcept { return anchors; }
    [[nodiscard]] std::uint32_t token_count() const noexcept { return tokens; }
    [[nodiscard]] std::size_t word_count() const noexcept { return values.size(); }
    [[nodiscard]] std::size_t directive_count() const noexcept { return anchors.size(); }
    [[nodiscard]] bool empty() const noexcept { return tokens==0; }
    [[nodiscard]] std::size_t storage_bytes() const noexcept { return values.capacity()*sizeof(std::uint32_t)+anchors.capacity()*sizeof(lexical_directive_anchor); }
private:
    file_id source_file;
    std::uint32_t source_size=0, last_offset=0, tokens=0;
    std::vector<std::uint32_t> values;
    std::vector<lexical_directive_anchor> anchors;
};
// Decode from an ordinary stream start or a directive anchor. `base` is the
// previous token's physical start (zero before the first token).
[[nodiscard]] inline bool decode_physical_token(std::span<const std::uint32_t> words,std::size_t& word,std::uint32_t& base,physical_token& out) noexcept {
    if(word>=words.size()) return false;
    auto i=word;const auto h=lexical_token::from_value(words[i++]);if(!h) return false;
    auto d=h.delta(),n=h.length();
    if(d==lexical_token::extended_delta){if(i==words.size()) return false;d=words[i++];}
    if(n==lexical_token::extended_length){if(i==words.size()) return false;n=words[i++];}
    if(d>std::uint32_t{0xffffffffu}-base) return false;
    base+=d;word=i;out={h.kind(),base,n};return true;
}
}
