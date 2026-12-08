#include "string_table.hpp"
#include <limits>
#include <string>
namespace cw::server {
std::string_view string_table::get(string_id id) const noexcept {
    if (!contains(id)) return {};
    const auto& r=records[id.value()-1];
    return {bytes.data()+r.offset,r.length};
}
std::string_view string_table::spelling(std::uint32_t slot) const noexcept {return get(string_id{slot});}
std::uint32_t string_table::persisted_encoding_hash(std::uint32_t slot) const noexcept {
    return slot && slot<=records.size()?records[slot-1].hash:0;
}
std::size_t string_table::storage_bytes() const noexcept {
    return records.capacity()*sizeof(string_record)+bytes.capacity()+index.capacity()*sizeof(string_slot);
}
string_table::probe_result string_table::probe(std::string_view value,std::uint32_t hash) const noexcept {
    if(index.empty()) return {{},0};
    const auto mask=index.size()-1;
    auto pos=static_cast<std::size_t>(hash)&mask;
    for(;;pos=(pos+1)&mask) {
        const auto& s=index[pos];
        if(!s.id) return {{},pos};
        if(s.hash==hash && get(s.id)==value) return {s.id,pos};
    }
}
bool string_table::grow_index() noexcept {
    if(index.size()>(std::numeric_limits<std::size_t>::max)()/2) return false;
    try {
        std::vector<string_slot> next(index.empty()?8:index.size()*2);
        const auto mask=next.size()-1;
        for(const auto& s:index) if(s.id) {
            auto pos=static_cast<std::size_t>(s.hash)&mask;
            while(next[pos].id) pos=(pos+1)&mask;
            next[pos]=s;
        }
        index.swap(next);
        return true;
    } catch (...) {return false;}
}
string_id string_table::find(std::string_view value) const noexcept {
    return find_prehashed(value,canonical_spelling_hash(value));
}
string_id string_table::find_prehashed(std::string_view value,std::uint32_t hash) const noexcept {
    return value.empty()?string_id{}:probe(value,hash?hash:1u).id;
}
server_status string_table::intern(std::string_view value,string_id& out) noexcept {
    return intern_prehashed(value,canonical_spelling_hash(value),out);
}
server_status string_table::intern_prehashed(std::string_view value,std::uint32_t hash,string_id& out) noexcept {
    out={};
    if(value.empty()) return server_status::project_configuration_invalid;
    hash=hash?hash:1u;
    const auto found=probe(value,hash);
    if(found.id) {out=found.id;return server_status::success;}
    constexpr auto limit=(std::numeric_limits<std::uint32_t>::max)();
    if(records.size()>=limit || value.size()>limit-bytes.size()) return server_status::io_error;
    auto pos=found.position;
    if(index.empty()||records.size()>=index.size()/2) {
        if(!grow_index()) return server_status::io_error;
        pos=probe(value,hash).position;
    }
    const auto old=bytes.size();
    try {
        // A caller may intern a substring of a spelling already in the arena.
        // Avoid invalidation during byte-vector growth; do not copy other input.
        std::string stable;
        if(!bytes.empty()) {
            const auto begin=reinterpret_cast<std::uintptr_t>(bytes.data());
            const auto address=reinterpret_cast<std::uintptr_t>(value.data());
            if(address>=begin && address-begin<bytes.size()) {
                if(value.size()>bytes.size()-(address-begin)) return server_status::project_configuration_invalid;
                stable.assign(value); value=stable;
            }
        }
        bytes.insert(bytes.end(),value.begin(),value.end());
        records.push_back({static_cast<std::uint32_t>(old),static_cast<std::uint32_t>(value.size()),hash});
        out=string_id{static_cast<std::uint32_t>(records.size())};
        index[pos]={hash,out};
        return server_status::success;
    } catch (...) {bytes.resize(old);return server_status::io_error;}
}
}
