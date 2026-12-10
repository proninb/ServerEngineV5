#include "semantic_objects.hpp"
#include <algorithm>
#include <iterator>
namespace cw::server {
namespace {
constexpr auto bad=server_status::project_configuration_invalid,ok=server_status::success,fail=server_status::io_error;
constexpr std::uint32_t mask=0x3fffffffu;
template<class T> bool room(std::vector<T>& v,std::size_t n){if(n>mask-v.size())return false;const auto required=v.size()+n;if(required>v.capacity())v.reserve(std::max(required,std::min<std::size_t>(mask,std::max<std::size_t>(8,v.capacity()*2))));return true;}
std::uint64_t mix(std::uint64_t x) noexcept{x=(x^(x>>30))*0xbf58476d1ce4e5b9ull;x=(x^(x>>27))*0x94d049bb133111ebull;return x^(x>>31);}
// Low 3 bits carry kind. Zero is a wide selector escape followed by two
// words. All 64-bit values survive, including extents beyond 2^29.
constexpr std::uint64_t short_max=0x1fffffffull;
semantic_step decode_step(std::span<const std::uint32_t> words,std::size_t& i) noexcept {
    auto word=words[i++];auto kind=word&7u;std::uint64_t value=word>>3;
    if(!kind){kind=word>>3;value=std::uint64_t{words[i]}|(std::uint64_t{words[i+1]}<<32);i+=2;}
    return {value,static_cast<semantic_step_kind>(kind),{}};
}
std::uint64_t hash_step(std::uint64_t h,const semantic_step& x) noexcept{return mix(h^mix(x.value)^static_cast<unsigned>(x.kind));}
std::uint64_t hash_path(semantic_type_ref r,std::span<const semantic_step> s) noexcept{return mix(r.value()^semantic_objects::selector_hash(s));}
std::uint64_t hash_target(semantic_endpoint e) noexcept{return mix((std::uint64_t{e.object.value()}<<32)|e.member.value());}
std::uint32_t fp(std::uint64_t h) noexcept{return static_cast<std::uint32_t>(h^(h>>32));}
template<class V> std::size_t vacant(const V& v,std::uint64_t h){auto p=static_cast<std::size_t>(h)&(v.size()-1);while(v[p].slot)p=(p+1)&(v.size()-1);return p;}
template<class V,class Hash> void grow(V& v,std::size_t count,Hash hash){if(!v.empty()&&count<v.size()/2)return;V next(v.empty()?8:v.size()*2);for(std::size_t i=0;i<count;++i){auto h=hash(static_cast<std::uint32_t>(i+1));next[vacant(next,h)]={fp(h),static_cast<std::uint32_t>(i+1)};}v.swap(next);}
bool cv(semantic_derived_kind k){return k==semantic_derived_kind::const_qualified||k==semantic_derived_kind::volatile_qualified;}
identity_ref named_id(semantic_type_ref t){return t.kind()==semantic_type_kind::named?identity_ref::from_raw(0x80000000u|t.payload()):identity_ref{};}
bool valid(semantic_value v){switch(v.kind){case semantic_value_kind::zero:return !v.bits()&&!v.operand;case semantic_value_kind::signed_integer:case semantic_value_kind::unsigned_integer:case semantic_value_kind::real:return !v.operand;case semantic_value_kind::byte_array:return v.operand!=0;case semantic_value_kind::byte_patch:{if(!v.operand||v.operand>255)return false;std::uint64_t m=0;for(unsigned i=0;i<8;++i)if(v.operand&(1u<<i))m|=std::uint64_t{255}<<(8*i);return !(v.bits()&~m);}default:return false;}}
}
std::uint32_t semantic_objects::find_object(identity_ref id) const noexcept{return id&&id.kind()==identity_kind::object&&id.slot()<locations.size()?locations[id.slot()]:0;}
const semantic_object* semantic_objects::object(std::uint32_t s) const noexcept{return s&&s<=objects.size()?&objects[s-1]:nullptr;}
semantic_value semantic_objects::construction(std::uint32_t s) const noexcept{auto* o=object(s);return o&&(o->state&mask)?defaults[(o->state&mask)-1]:semantic_value{};}
server_status semantic_objects::add_object(identity_ref id,semantic_type_ref t,std::uint32_t flags,semantic_value v,std::uint32_t& out) noexcept{
    out=0;if(!identities.contains(id)||id.kind()!=identity_kind::object||!types.contains(t)||(flags&mask)||!valid(v)||(!(flags&explicit_initial)&&v!=semantic_value{}))return bad;
    if(auto s=find_object(id)){const auto& o=*object(s);if(o.type!=t||(o.state&~mask)!=flags||construction(s)!=v)return bad;out=s;return ok;}
    try{if(!room(objects,1)||((flags&explicit_initial)&&!room(defaults,1)))return fail;if(id.slot()>=locations.size())locations.resize(static_cast<std::size_t>(id.slot())+1);if(flags&explicit_initial){defaults.push_back(v);flags|=static_cast<std::uint32_t>(defaults.size());}objects.push_back({id,t,flags});out=static_cast<std::uint32_t>(objects.size());locations[id.slot()]=out;return ok;}catch(...){return fail;}
}
// Pending eligibility is private to the Object Domain. Ordinary zero-state
// objects cannot be completed through the extern API.
server_status semantic_objects::declare_extern_object(identity_ref id,semantic_type_ref t,std::uint32_t& out,bool& created) noexcept {
    out=0;created=false;
    if(!identities.contains(id)||id.kind()!=identity_kind::object||!types.contains(t))return bad;
    if(const auto slot=find_object(id)){const auto* entry=object(slot);if(!entry||entry->type!=t)return bad;out=slot;return ok;}
    const auto status=add_object(id,t,0,{},out);if(status!=ok)return status;
    try{if(!pending_externs.insert(out).second)return bad;created=true;return ok;}catch(...){return fail;}
}
server_status semantic_objects::complete_extern_object(identity_ref id,semantic_type_ref t,std::uint32_t flags,semantic_value v,std::uint32_t& out) noexcept {
    out=0;
    if(!identities.contains(id)||id.kind()!=identity_kind::object||!types.contains(t)||(flags!=0&&flags!=explicit_initial)||!valid(v)||(!flags&&v!=semantic_value{}))return bad;
    const auto slot=find_object(id);if(!slot||slot>objects.size()||!pending_externs.contains(slot))return bad;
    auto& entry=objects[slot-1];if(entry.type!=t||entry.state!=0)return bad;
    try{if(flags){if(!room(defaults,1))return fail;defaults.push_back(v);entry.state=flags|static_cast<std::uint32_t>(defaults.size());}
        pending_externs.erase(slot);out=slot;return ok;}catch(...){return fail;}
}
const semantic_path* semantic_objects::path(std::uint32_t s) const noexcept{return s&&s<=paths.size()?&paths[s-1]:nullptr;}
std::span<const std::uint32_t> semantic_objects::words(std::uint32_t s) const noexcept{auto* p=path(s);return p?std::span<const std::uint32_t>{path_words}.subspan(p->steps.begin,p->steps.count):std::span<const std::uint32_t>{};}
std::vector<semantic_step> semantic_objects::steps(std::uint32_t s) const {auto w=words(s);std::vector<semantic_step> result;result.reserve(w.size());for(std::size_t i=0;i<w.size();)result.push_back(decode_step(w,i));return result;}
bool semantic_objects::next_step(std::uint32_t slot,std::size_t& offset,semantic_step& out) const noexcept{auto w=words(slot);if(offset>=w.size())return false;const auto word=w[offset];if(!(word&7u)&&w.size()-offset<3)return false;out=decode_step(w,offset);return true;}
bool semantic_objects::path_matches(std::uint32_t s,std::span<const semantic_step> input) const noexcept{if(!path(s))return false;auto w=words(s);std::size_t i=0;for(const auto& step:input){if(i==w.size()||decode_step(w,i)!=step)return false;}return i==w.size();}
std::uint64_t semantic_objects::selector_hash(std::span<const semantic_step> s) noexcept{std::uint64_t h=0x9e3779b97f4a7c15ull;for(const auto& x:s)h=hash_step(h,x);return h;}
std::uint64_t semantic_objects::selector_hash(std::uint32_t s) const noexcept{std::uint64_t h=0x9e3779b97f4a7c15ull;auto w=words(s);for(std::size_t i=0;i<w.size();)h=hash_step(h,decode_step(w,i));return h;}
server_status semantic_objects::append_path(semantic_type_ref root,std::span<const semantic_step> s,semantic_type_ref leaf,std::uint32_t& out) noexcept{
    out=0;if(!root||!leaf||s.size()>mask)return bad;std::size_t n=0;
    for(const auto& x:s){const auto kind=static_cast<unsigned>(x.kind);if(kind<1||kind>4||std::any_of(std::begin(x.reserved),std::end(x.reserved),[](auto b){return b!=0;}))return bad;const auto width=x.value<=short_max?1u:3u;if(n>mask-width)return fail;n+=width;}
    try{if(!room(paths,1)||!room(path_words,n))return fail;const auto begin=static_cast<std::uint32_t>(path_words.size());
        for(const auto& x:s){const auto kind=static_cast<std::uint32_t>(x.kind);if(x.value<=short_max)path_words.push_back((static_cast<std::uint32_t>(x.value)<<3)|kind);else{path_words.push_back(kind<<3);path_words.push_back(static_cast<std::uint32_t>(x.value));path_words.push_back(static_cast<std::uint32_t>(x.value>>32));}}
        paths.push_back({{begin,static_cast<std::uint32_t>(n)},root,leaf});out=static_cast<std::uint32_t>(paths.size());return ok;
    }catch(...){return fail;}
}
server_status semantic_objects::append_program_path(semantic_type_ref root,std::span<const semantic_step> s,semantic_type_ref leaf,std::uint32_t& out) noexcept{
    if(program_mode!=semantic_program_mode::selective){++program_paths;return append_path(root,s,leaf,out);}
    return append_program_path_hashed(root,s,leaf,selector_hash(s),out);
}
server_status semantic_objects::append_program_path_hashed(semantic_type_ref root,std::span<const semantic_step> s,semantic_type_ref leaf,std::uint64_t selector_hash_value,std::uint32_t& out) noexcept{
    ++program_paths;out=0;
    // Optional bounded positive-only sharing. Misses append directly; no global
    // interning, no resize/rehash, no compulsory compression pass.
    if(program_mode==semantic_program_mode::selective){try{if(program_cache.empty())program_cache.resize(4096);}catch(...){program_mode=semantic_program_mode::direct;return append_path(root,s,leaf,out);}const auto h=mix(root.value()^selector_hash_value);auto& e=program_cache[static_cast<std::size_t>(h)&(program_cache.size()-1)];if(e.slot&&e.hash==h){const auto* p=path(e.slot);if(p->root==root&&p->value==leaf&&path_matches(e.slot,s)){out=e.slot;++shared_paths;return ok;}}auto st=append_path(root,s,leaf,out);if(st==ok)e={h,out};return st;}
    return append_path(root,s,leaf,out);
}
server_status semantic_objects::reuse_construction_path(semantic_type_ref root,std::uint32_t source,semantic_type_ref leaf,std::uint32_t& out) noexcept{
    out=0;const auto* p=path(source);if(!root||!p||!leaf||p->value!=leaf)return bad;
    // Copy range before reserve invalidates p. Do not insert into canonical index.
    const auto range=p->steps;
    try{if(!room(paths,1))return fail;paths.push_back({range,root,leaf});out=static_cast<std::uint32_t>(paths.size());++program_paths;return ok;}catch(...){return fail;}
}
server_status semantic_objects::program_endpoint(semantic_type_ref root,std::span<const semantic_step> s,semantic_type_ref leaf,semantic_endpoint_ref& out) noexcept{
    out={};if(!root||!leaf)return bad;
    if(s.size()==1&&s[0].kind==semantic_step_kind::member&&s[0].value<=mask){out=semantic_endpoint_ref::member(static_cast<std::uint32_t>(s[0].value));++inline_endpoints;return ok;}
    if(s.size()==2){const auto pair=semantic_endpoint_ref::pair(s[0],s[1]);if(pair){out=pair;++inline_endpoints;++inline_pairs;return ok;}}
    std::uint32_t id=0;auto st=append_program_path(root,s,leaf,id);if(st==ok)out=semantic_endpoint_ref::path(id);return st;
}
bool semantic_objects::resolve_path(semantic_type_ref root,std::span<const semantic_step> s,semantic_type_ref& out) const noexcept{
    out={};if(!types.contains(root))return false;auto t=root;
    for(const auto& step:s){if(std::any_of(std::begin(step.reserved),std::end(step.reserved),[](auto v){return v!=0;}))return false;
        const semantic_derived* d;while((d=types.derived(t))&&cv(d->kind))t=d->child;
        switch(step.kind){case semantic_step_kind::dereference:if(step.value||!d||(d->kind!=semantic_derived_kind::pointer&&d->kind!=semantic_derived_kind::lvalue_reference&&d->kind!=semantic_derived_kind::rvalue_reference))return false;t=d->child;break;
        case semantic_step_kind::array_index:if(!d||d->kind!=semantic_derived_kind::bounded_array||step.value>=d->extent)return false;t=d->child;break;
        case semantic_step_kind::base:{auto b=types.bases(named_id(t));if(step.value>=b.size()||(b[static_cast<std::size_t>(step.value)].flags&1))return false;t=types.named(b[static_cast<std::size_t>(step.value)].who);break;}
        case semantic_step_kind::member:{auto id=named_id(t);auto* r=types.find(id);auto m=types.members(id);if(!r||!r->defined||r->kind!=semantic_named_kind::record||step.value>=m.size())return false;t=m[static_cast<std::size_t>(step.value)].type;break;}
        default:return false;}
    }if(!types.contains(t))return false;out=t;return true;
}
server_status semantic_objects::intern_path(semantic_type_ref root,std::span<const semantic_step> s,std::uint32_t& out,semantic_type_ref& val) noexcept{
    for(const auto& x:s)for(auto b:x.reserved)if(b){out=0;val={};return bad;}
    return intern_path_impl(root,s,{},out,val);
}
server_status semantic_objects::intern_resolved_path(semantic_type_ref root,std::span<const semantic_step> s,semantic_type_ref resolved,std::uint32_t& out) noexcept{
    out=0;if(!types.contains(root)||!types.contains(resolved))return bad;
    semantic_type_ref leaf;return intern_path_impl(root,s,resolved,out,leaf);
}
server_status semantic_objects::intern_path_impl(semantic_type_ref root,std::span<const semantic_step> s,semantic_type_ref resolved,std::uint32_t& out,semantic_type_ref& val) noexcept{
    out=0;val={};const auto h=hash_path(root,s);std::size_t p=0;
    if(!path_index.empty()){p=static_cast<std::size_t>(h)&(path_index.size()-1);while(path_index[p].slot){auto i=path_index[p];const auto* r=path(i.slot);if(i.hash==h&&r->root==root&&path_matches(i.slot,s)){if(resolved&&resolved!=r->value)return bad;out=i.slot;val=r->value;return ok;}p=(p+1)&(path_index.size()-1);}}
    if(!resolved&&!resolve_path(root,s,resolved))return bad;
    try{if(path_index.empty()||canonical_count>=path_index.size()/2){std::vector<path_slot> next(path_index.empty()?8:path_index.size()*2);for(auto e:path_index)if(e.slot)next[vacant(next,e.hash)]=e;path_index.swap(next);p=vacant(path_index,h);}
        const auto st=append_path(root,s,resolved,out);if(st!=ok)return st;path_index[p]={h,out};++canonical_count;val=resolved;return ok;
    }catch(...){return fail;}
}
bool semantic_objects::endpoint_type(semantic_endpoint e,semantic_type_ref& out) const noexcept{
    out={};auto* o=object(find_object(e.object));if(!o||!e.member)return false;if(e.member.is_path()){auto* p=path(e.member.payload());if(!p||p->root!=o->type)return false;out=p->value;return true;}
    if(!e.member.is_member())return false; // inline pairs are program-only, not canonical object keys
    const semantic_step step{e.member.payload(),semantic_step_kind::member,{}};return resolve_path(o->type,std::span{&step,1},out);
}
bool semantic_objects::scalar_target(semantic_type_ref t) const noexcept{const semantic_derived* d;while((d=types.derived(t))&&d->kind==semantic_derived_kind::volatile_qualified)t=d->child;if(d)return d->kind==semantic_derived_kind::pointer||(d->kind==semantic_derived_kind::bounded_array&&d->child==prepared_types::intrinsic(semantic_intrinsic::char_type));if(t.kind()==semantic_type_kind::intrinsic)return t!=prepared_types::intrinsic(semantic_intrinsic::void_type);auto* r=types.find(named_id(t));return r&&(r->kind==semantic_named_kind::enumeration||r->kind==semantic_named_kind::nominal_scalar);}
server_status semantic_objects::initialize(semantic_endpoint target,semantic_value v,bool& replaced) noexcept{
    replaced=false;semantic_type_ref t;if(!endpoint_type(target,t)||!scalar_target(t)||!valid(v))return bad;
    const auto h=hash_target(target);if(!write_index.empty()){auto p=static_cast<std::size_t>(h)&(write_index.size()-1);while(write_index[p].slot){auto i=write_index[p];auto& w=writes[i.slot-1];if(i.fingerprint==fp(h)&&w.target==target){replaced=true;if(w.value.kind==semantic_value_kind::byte_patch&&v.kind==semantic_value_kind::byte_patch){replaced=(w.value.operand&v.operand)!=0;std::uint64_t m=0;for(unsigned j=0;j<8;++j)if(v.operand&(1u<<j))m|=std::uint64_t{255}<<(8*j);auto merged=semantic_value::constant(v.kind,(w.value.bits()&~m)|v.bits());merged.operand=w.value.operand|v.operand;v=merged;}w.value=v;return ok;}p=(p+1)&(write_index.size()-1);}}
    try{if(!room(writes,1))return fail;grow(write_index,writes.size(),[&](auto i){return hash_target(writes[i-1].target);});auto p=vacant(write_index,h);writes.push_back({target,v});write_index[p]={fp(h),static_cast<std::uint32_t>(writes.size())};return ok;}catch(...){return fail;}
}
// One canonical target -> one stable explicit override slot. No expansion of
// type-owned binding programs. Checked endpoint shape; caller validates types.
std::uint32_t semantic_objects::link_at(semantic_endpoint target) const noexcept {
    if(link_index.empty())return 0;const auto h=hash_target(target);
    auto p=static_cast<std::size_t>(h)&(link_index.size()-1);
    while(link_index[p].slot){const auto i=link_index[p];if(i.fingerprint==fp(h)&&links[i.slot-1].target==target)return i.slot;p=(p+1)&(link_index.size()-1);}return 0;
}
const semantic_initialization* semantic_objects::initialization_at(semantic_endpoint target) const noexcept {
    if(write_index.empty())return nullptr;const auto h=hash_target(target);
    auto p=static_cast<std::size_t>(h)&(write_index.size()-1);
    while(write_index[p].slot){const auto i=write_index[p];if(i.fingerprint==fp(h)&&writes[i.slot-1].target==target)return &writes[i.slot-1];p=(p+1)&(write_index.size()-1);}return nullptr;
}
server_status semantic_objects::bind(semantic_endpoint source,semantic_endpoint target,std::uint32_t& slot,bool& replaced,semantic_endpoint* previous) noexcept {
    slot=0;replaced=false;semantic_type_ref from,to;
    if(!endpoint_type(source,from)||!endpoint_type(target,to))return bad;
    auto t=to;const semantic_derived* d;while((d=types.derived(t))&&cv(d->kind))t=d->child;
    if(!d||(d->kind!=semantic_derived_kind::pointer&&d->kind!=semantic_derived_kind::lvalue_reference&&d->kind!=semantic_derived_kind::rvalue_reference))return bad;
    if(initialization_at(target))return bad;
    if((slot=link_at(target))!=0){if(previous)*previous=links[slot-1].source;links[slot-1].source=source;replaced=true;return ok;}
    try{if(!room(links,1))return fail;grow(link_index,links.size(),[&](auto i){return hash_target(links[i-1].target);});const auto h=hash_target(target);const auto p=vacant(link_index,h);links.push_back({source,target});slot=static_cast<std::uint32_t>(links.size());link_index[p]={fp(h),slot};return ok;}catch(...){return fail;}
}
std::size_t semantic_objects::storage_bytes() const noexcept{return locations.capacity()*sizeof(std::uint32_t)+objects.capacity()*sizeof(semantic_object)+defaults.capacity()*sizeof(semantic_value)+paths.capacity()*sizeof(semantic_path)+path_words.capacity()*sizeof(std::uint32_t)+(path_index.capacity()+program_cache.capacity())*sizeof(path_slot)+write_index.capacity()*sizeof(index_slot)+writes.capacity()*sizeof(semantic_initialization)+link_index.capacity()*sizeof(index_slot)+links.capacity()*sizeof(semantic_link_override);}
}
