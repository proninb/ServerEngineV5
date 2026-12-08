#include "semantic_objects.hpp"
#include <algorithm>
#include <iterator>
namespace cw::server {
namespace {
constexpr auto bad=server_status::project_configuration_invalid,ok=server_status::success,fail=server_status::io_error;
constexpr std::uint32_t mask=0x3fffffffu;
template<class T> bool room(std::vector<T>& v,std::size_t n){if(n>mask-v.size())return false;const auto required=v.size()+n;if(required>v.capacity())v.reserve(std::max(required,std::min<std::size_t>(mask,std::max<std::size_t>(8,v.capacity()*2))));return true;}
std::uint64_t mix(std::uint64_t x) noexcept{x=(x^(x>>30))*0xbf58476d1ce4e5b9ull;x=(x^(x>>27))*0x94d049bb133111ebull;return x^(x>>31);}
std::uint64_t hash_path(semantic_type_ref r,std::span<const semantic_step> s) noexcept{auto h=mix(r.value());for(auto x:s)h=mix(h^mix(x.value)^static_cast<unsigned>(x.kind));return h;}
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
const semantic_path* semantic_objects::path(std::uint32_t s) const noexcept{return s&&s<=paths.size()?&paths[s-1]:nullptr;}
std::span<const semantic_step> semantic_objects::steps(std::uint32_t s) const noexcept{auto* p=path(s);return p?std::span<const semantic_step>{path_steps}.subspan(p->steps.begin,p->steps.count):std::span<const semantic_step>{};}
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
    out=0;val={};for(const auto& x:s)for(auto b:x.reserved)if(b)return bad;
    const auto h=hash_path(root,s);if(!path_index.empty()){auto p=static_cast<std::size_t>(h)&(path_index.size()-1);while(path_index[p].slot){auto i=path_index[p];const auto* r=path(i.slot);if(i.fingerprint==fp(h)&&r->root==root&&std::ranges::equal(steps(i.slot),s)){out=i.slot;val=r->value;return ok;}p=(p+1)&(path_index.size()-1);}}
    semantic_type_ref resolved;if(!resolve_path(root,s,resolved))return bad;
    try{if(!room(paths,1)||!room(path_steps,s.size()))return fail;grow(path_index,paths.size(),[&](auto i){return hash_path(path(i)->root,steps(i));});const auto p=vacant(path_index,h);const auto begin=static_cast<std::uint32_t>(path_steps.size());path_steps.insert(path_steps.end(),s.begin(),s.end());paths.push_back({{begin,static_cast<std::uint32_t>(s.size())},root,resolved});out=static_cast<std::uint32_t>(paths.size());path_index[p]={fp(h),out};val=resolved;return ok;}catch(...){return fail;}
}
bool semantic_objects::endpoint_type(semantic_endpoint e,semantic_type_ref& out) const noexcept{
    out={};auto* o=object(find_object(e.object));if(!o||!e.member)return false;if(e.member.is_path()){auto* p=path(e.member.payload());if(!p||p->root!=o->type)return false;out=p->value;return true;}
    const semantic_step step{e.member.payload(),semantic_step_kind::member,{}};return resolve_path(o->type,std::span{&step,1},out);
}
bool semantic_objects::scalar_target(semantic_type_ref t) const noexcept{const semantic_derived* d;while((d=types.derived(t))&&d->kind==semantic_derived_kind::volatile_qualified)t=d->child;if(d)return d->kind==semantic_derived_kind::pointer||(d->kind==semantic_derived_kind::bounded_array&&d->child==prepared_types::intrinsic(semantic_intrinsic::char_type));if(t.kind()==semantic_type_kind::intrinsic)return t!=prepared_types::intrinsic(semantic_intrinsic::void_type);auto* r=types.find(named_id(t));return r&&(r->kind==semantic_named_kind::enumeration||r->kind==semantic_named_kind::nominal_scalar);}
server_status semantic_objects::initialize(semantic_endpoint target,semantic_value v,bool& replaced) noexcept{
    replaced=false;semantic_type_ref t;if(!endpoint_type(target,t)||!scalar_target(t)||!valid(v))return bad;
    const auto h=hash_target(target);if(!write_index.empty()){auto p=static_cast<std::size_t>(h)&(write_index.size()-1);while(write_index[p].slot){auto i=write_index[p];auto& w=writes[i.slot-1];if(i.fingerprint==fp(h)&&w.target==target){replaced=true;if(w.value.kind==semantic_value_kind::byte_patch&&v.kind==semantic_value_kind::byte_patch){replaced=(w.value.operand&v.operand)!=0;std::uint64_t m=0;for(unsigned j=0;j<8;++j)if(v.operand&(1u<<j))m|=std::uint64_t{255}<<(8*j);auto merged=semantic_value::constant(v.kind,(w.value.bits()&~m)|v.bits());merged.operand=w.value.operand|v.operand;v=merged;}w.value=v;return ok;}p=(p+1)&(write_index.size()-1);}}
    try{if(!room(writes,1))return fail;grow(write_index,writes.size(),[&](auto i){return hash_target(writes[i-1].target);});auto p=vacant(write_index,h);writes.push_back({target,v});write_index[p]={fp(h),static_cast<std::uint32_t>(writes.size())};return ok;}catch(...){return fail;}
}
std::size_t semantic_objects::storage_bytes() const noexcept{return locations.capacity()*sizeof(std::uint32_t)+objects.capacity()*sizeof(semantic_object)+defaults.capacity()*sizeof(semantic_value)+paths.capacity()*sizeof(semantic_path)+path_steps.capacity()*sizeof(semantic_step)+(path_index.capacity()+write_index.capacity())*sizeof(index_slot)+writes.capacity()*sizeof(semantic_initialization);}
}
