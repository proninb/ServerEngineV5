#include "identity.hpp"
#include <limits>
namespace cw::server {
namespace {
std::uint32_t fingerprint(std::uint64_t hash) noexcept {
    const auto f=static_cast<std::uint32_t>(hash^(hash>>32));return f?f:1u;
}
bool declaration_kind(identity_kind kind) noexcept {return kind>=identity_kind::namespace_scope&&kind<=identity_kind::object;}
}
std::uint64_t identity_space::hash_key(identity_ref parent,string_id name,identity_kind kind) noexcept {
    auto v=(static_cast<std::uint64_t>(parent.value())|(static_cast<std::uint64_t>(name.value())<<32))^(static_cast<std::uint64_t>(kind)*0x9e3779b97f4a7c15ULL);
    v^=v>>30;v*=0xbf58476d1ce4e5b9ULL;v^=v>>27;v*=0x94d049bb133111ebULL;v^=v>>31;return v;
}
bool identity_space::contains(identity_ref id) const noexcept {
    if(!id)return false;
    if(id.slot()==1)return id==root();
    return id.slot()<=size()&&kind_at(id.slot()-2)==id.kind();
}
bool identity_space::record(identity_ref id,identity_record& out) const noexcept {
    out={};if(!contains(id))return false;
    if(id.slot()!=1)out=records[id.slot()-2];
    return true;
}
identity_ref identity_space::at_slot(std::uint32_t slot) const noexcept {
    if(slot==1)return root();
    return slot>=2&&slot<=size()?identity_ref::make(slot,kind_at(slot-2)):identity_ref{};
}
std::size_t identity_space::storage_bytes() const noexcept {
    return records.capacity()*sizeof(identity_record)+flags.capacity()*sizeof(std::uint8_t)+index.capacity()*sizeof(identity_slot);
}
identity_space::probe_result identity_space::probe(identity_ref parent,string_id name,identity_kind kind,std::uint64_t hash) const noexcept {
    if(index.empty())return {{},0};
    const auto mask=index.size()-1; const auto f=fingerprint(hash);
    auto pos=static_cast<std::size_t>(hash)&mask;
    for(;;pos=(pos+1)&mask) {
        const auto& s=index[pos];if(!s.id)return {{},pos};
        if(s.fingerprint==f&&s.id.kind()==kind) {
            const auto& r=records[s.id.slot()-2];
            if(r.parent==parent&&r.name==name)return {s.id,pos};
        }
    }
}
bool identity_space::grow_index() noexcept {
    if(index.size()>(std::numeric_limits<std::size_t>::max)()/2)return false;
    try {
        std::vector<identity_slot> next(index.empty()?8:index.size()*2);
        const auto mask=next.size()-1;
        for(std::size_t i=0;i<records.size();++i) {
            const auto& r=records[i]; const auto hash=hash_key(r.parent,r.name,kind_at(i));
            auto pos=static_cast<std::size_t>(hash)&mask;
            while(next[pos].id)pos=(pos+1)&mask;
            next[pos]={fingerprint(hash),identity_ref::make(static_cast<std::uint32_t>(i+2),kind_at(i))};
        }
        index.swap(next);return true;
    }catch(...){return false;}
}
identity_ref identity_space::find(identity_ref parent,string_id name,identity_kind kind) const noexcept {
    if(!contains(parent)||!strings.contains(name)||!declaration_kind(kind)||!has_child_kind(parent,kind))return {};
    return probe(parent,name,kind,hash_key(parent,name,kind)).id;
}
identity_ref identity_space::find_visible(identity_ref from,string_id name,identity_kind kind,
    std::uint64_t* scopes,std::uint64_t* table_probes) const noexcept {
    if(!contains(from)||!strings.contains(name)||!declaration_kind(kind))return {};
    for(auto current=from;current;){
        if(scopes)++*scopes;
        if(has_child_kind(current,kind)){
            if(table_probes)++*table_probes;
            if(const auto found=probe(current,name,kind,hash_key(current,name,kind)).id)return found;
        }
        if(current==root())break;
        current=records[current.slot()-2].parent;
    }
    return {};
}
server_status identity_space::resolve(identity_ref parent,string_id name,identity_kind kind,identity_ref& out) noexcept {
    out={};
    if(!contains(parent)||!strings.contains(name)||!declaration_kind(kind))return server_status::project_configuration_invalid;
    const auto hash=hash_key(parent,name,kind);const auto found=probe(parent,name,kind,hash);
    if(found.id){out=found.id;return server_status::success;}
    if(size()>=identity_ref::maximum_slot)return server_status::io_error;
    auto pos=found.position;
    if(index.empty()||records.size()>=index.size()/2){if(!grow_index())return server_status::io_error;pos=probe(parent,name,kind,hash).position;}
    try {
        records.push_back({parent,name});
        try{flags.push_back(static_cast<std::uint8_t>(kind));}catch(...){records.pop_back();throw;}
        out=identity_ref::make(static_cast<std::uint32_t>(size()),kind);
        index[pos]={fingerprint(hash),out};
        auto& parent_flags=parent.slot()==1?root_flags:flags[parent.slot()-2];
        parent_flags|=child_bit(kind);return server_status::success;
    }catch(...){return server_status::io_error;}
}
}
