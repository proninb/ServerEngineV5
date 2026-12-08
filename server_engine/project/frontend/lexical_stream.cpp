#include "lexical_stream.hpp"
#include <algorithm>
#include <limits>
namespace cw::server {
namespace {
constexpr auto max32=(std::numeric_limits<std::uint32_t>::max)();
bool directive(token_kind k) noexcept { return k>=token_kind::pp_include && k<=token_kind::pp_unknown; }
// Reserve before committing either of the two streams. Geometric growth only.
template<class T> bool room(std::vector<T>& v,std::size_t n) {
    if(n>v.max_size()-v.size()) return false;
    const auto required=v.size()+n;
    if(required<=v.capacity()) return true;
    const auto cap=v.capacity();
    v.reserve((std::max)(required,cap>v.max_size()/2?v.max_size():(std::max)(std::size_t{16},cap*2)));
    return true;
}
}
server_status lexical_stream::reset(file_id file,std::size_t size) noexcept {
    if(!file||size>max32) return server_status::project_configuration_invalid;
    source_file={}; values.clear();anchors.clear();tokens=last_offset=source_size=0;
    try { values.reserve(size/4+16); } catch(...) { return server_status::io_error; }
    source_file=file;source_size=static_cast<std::uint32_t>(size);
    return server_status::success;
}
server_status lexical_stream::append(token_kind kind,std::uint32_t offset,std::uint32_t length,std::uint32_t) noexcept {
    if(!source_file||offset>source_size||length>source_size-offset||(tokens&&offset<last_offset)||kind==token_kind::invalid)
        return server_status::project_configuration_invalid;
    if(tokens==max32) return server_status::io_error;
    const auto delta=offset-last_offset;
    const bool big_delta=delta>lexical_token::inline_delta_max,big_length=length>lexical_token::inline_length_max;
    const auto header=lexical_token::make(kind,big_delta?lexical_token::extended_delta:delta,big_length?lexical_token::extended_length:length);
    if(!header) return server_status::io_error;
    const bool anchor=directive(kind);
    if(anchor&&(values.size()>max32||anchors.size()==max32)) return server_status::io_error;
    try { if(!room(values,1u+big_delta+big_length)||(anchor&&!room(anchors,1))) return server_status::io_error; }
    catch(...) { return server_status::io_error; }
    if(anchor) anchors.push_back({static_cast<std::uint32_t>(values.size()),last_offset});
    values.push_back(header.value());if(big_delta) values.push_back(delta);if(big_length) values.push_back(length);
    last_offset=offset;++tokens;return server_status::success;
}
bool decode_physical_token(std::span<const std::uint32_t> words,std::size_t& word,std::uint32_t& base,physical_token& out) noexcept {
    if(word>=words.size()) return false;
    auto i=word;const auto h=lexical_token::from_value(words[i++]);if(!h) return false;
    auto d=h.delta(),n=h.length();
    if(d==lexical_token::extended_delta){if(i==words.size()) return false;d=words[i++];}
    if(n==lexical_token::extended_length){if(i==words.size()) return false;n=words[i++];}
    if(d>max32-base) return false;
    base+=d;word=i;out={h.kind(),base,n};return true;
}
}
