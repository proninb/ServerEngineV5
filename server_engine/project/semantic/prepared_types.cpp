#include "prepared_types.hpp"
#include <algorithm>
#include <limits>
namespace cw::server {
namespace {
constexpr auto bad=server_status::project_configuration_invalid;
constexpr auto ok=server_status::success;
constexpr auto fail=server_status::io_error;
constexpr std::uint32_t max_slot=0x3fffffffu;
template<class T> bool reserve_append(std::vector<T>& v,std::size_t n){
    if(n>max_slot-v.size())return false;
    const auto needed=v.size()+n;
    if(needed>v.capacity())v.reserve(std::max(needed,std::min<std::size_t>(max_slot,std::max<std::size_t>(8,v.capacity()*2))));
    return true;
}
template<class T> std::span<const T> range(const std::vector<T>& v,semantic_range r) noexcept {return std::span<const T>{v}.subspan(r.begin,r.count);}
bool valid_kind(semantic_record_kind k) noexcept{return k>=semantic_record_kind::structure&&k<=semantic_record_kind::union_type;}
bool compatible(semantic_record_kind a,semantic_record_kind b) noexcept{return (a==semantic_record_kind::union_type)==(b==semantic_record_kind::union_type);}
bool access(semantic_access a) noexcept{return a>=semantic_access::public_access&&a<=semantic_access::private_access;}
bool reference(semantic_derived_kind k) noexcept{return k==semantic_derived_kind::lvalue_reference||k==semantic_derived_kind::rvalue_reference;}
bool array(semantic_derived_kind k) noexcept{return k==semantic_derived_kind::bounded_array||k==semantic_derived_kind::unbounded_array;}
bool cv(semantic_derived_kind k) noexcept{return k==semantic_derived_kind::const_qualified||k==semantic_derived_kind::volatile_qualified;}
bool valid_value(semantic_value v) noexcept{
    switch(v.kind){
    case semantic_value_kind::zero:case semantic_value_kind::unsupported:return v.bits()==0&&v.operand==0;
    case semantic_value_kind::signed_integer:case semantic_value_kind::unsigned_integer:case semantic_value_kind::real:return v.operand==0;
    case semantic_value_kind::member_binding:case semantic_value_kind::object_binding:return v.bits()==0&&v.operand!=0;
    case semantic_value_kind::byte_array:return v.operand!=0;
    case semantic_value_kind::byte_patch:{if(!v.operand||v.operand>255)return false;std::uint64_t mask=0;for(unsigned i=0;i<8;++i)if(v.operand&(1u<<i))mask|=std::uint64_t{255}<<(8*i);return !(v.bits()&~mask);}
    }return false;
}
std::uint32_t fingerprint(std::uint64_t h) noexcept{const auto f=static_cast<std::uint32_t>(h^(h>>32));return f?f:1;}
}
semantic_type_ref prepared_types::intrinsic(semantic_intrinsic t) noexcept{return t>semantic_intrinsic::none&&t<=semantic_intrinsic::nullptr_type?semantic_type_ref{semantic_type_kind::intrinsic,static_cast<std::uint32_t>(t)}:semantic_type_ref{};}
std::uint32_t prepared_types::record_slot(identity_ref id) const noexcept{return id&&id.kind()==identity_kind::type&&id.slot()<locations.size()?locations[id.slot()]:0;}
const semantic_named_type* prepared_types::find(identity_ref id) const noexcept{const auto slot=record_slot(id);return slot?&records[slot-1]:nullptr;}
semantic_type_ref prepared_types::named(identity_ref id) const noexcept{return who.contains(id)&&id.kind()==identity_kind::type?semantic_type_ref{semantic_type_kind::named,id.slot()}:semantic_type_ref{};}
bool prepared_types::contains(semantic_type_ref t) const noexcept{
    if(!t)return false;
    switch(t.kind()){
    case semantic_type_kind::intrinsic:return t.payload()<=static_cast<std::uint32_t>(semantic_intrinsic::nullptr_type);
    case semantic_type_kind::named:return find(identity_ref::from_raw(0x80000000u|t.payload()))!=nullptr;
    case semantic_type_kind::derived:return t.payload()<=expressions.size();
    default:return false;
    }
}
const semantic_derived* prepared_types::derived(semantic_type_ref t) const noexcept{return t.kind()==semantic_type_kind::derived&&contains(t)?&expressions[t.payload()-1]:nullptr;}
std::span<const semantic_member> prepared_types::members(identity_ref id) const noexcept{const auto* r=find(id);return r?range(fields,r->members):std::span<const semantic_member>{};}
std::span<const semantic_base> prepared_types::bases(identity_ref id) const noexcept{const auto* r=find(id);return r?range(parents,r->bases):std::span<const semantic_base>{};}
std::span<const semantic_instruction> prepared_types::program(identity_ref id) const noexcept{const auto* r=find(id);return r?range(instructions,r->program):std::span<const semantic_instruction>{};}
semantic_value prepared_types::construction(identity_ref id,std::uint32_t local) const noexcept{const auto p=program(id);const auto it=std::lower_bound(p.begin(),p.end(),local,[](const auto& op,auto x){return op.member<x;});return it!=p.end()&&it->member==local?it->value:semantic_value{};}
std::uint32_t prepared_types::find_member(identity_ref id,string_id name) const noexcept{const auto* r=find(id);std::uint32_t local=no_member;if(r)(void)lookup_member(*r,name,local);return local;}
const semantic_member* prepared_types::lookup_member(const semantic_named_type& record,string_id name,std::uint32_t& local) const noexcept{
    local=no_member;if(!name)return nullptr;const auto p=range(member_index,record.members);const auto it=std::lower_bound(p.begin(),p.end(),name.value(),[](const auto& m,auto n){return m.name<n;});
    if(it==p.end()||it->name!=name.value()||it->local>=record.members.count)return nullptr;local=it->local;return &fields[record.members.begin+local];
}
std::span<const semantic_base> prepared_types::bases(const semantic_named_type& record) const noexcept{return range(parents,record.bases);}
server_status prepared_types::append_type(semantic_named_type r) noexcept{
    try{if(!reserve_append(records,1))return fail;if(r.who.slot()>=locations.size())locations.resize(static_cast<std::size_t>(r.who.slot())+1);records.push_back(r);locations[r.who.slot()]=static_cast<std::uint32_t>(records.size());return ok;}catch(...){return fail;}
}
server_status prepared_types::declare_record(identity_ref id,semantic_record_kind kind) noexcept{
    if(!who.contains(id)||id.kind()!=identity_kind::type||!valid_kind(kind))return bad;
    if(const auto* r=find(id))return r->kind==semantic_named_kind::record&&compatible(r->record_kind,kind)?ok:bad;
    semantic_named_type r{};r.who=id;r.record_kind=kind;return append_type(r);
}
server_status prepared_types::define_scalar(identity_ref id,semantic_intrinsic storage,bool nominal) noexcept{
    if(!who.contains(id)||id.kind()!=identity_kind::type||storage<semantic_intrinsic::bool_type||storage>semantic_intrinsic::long_double_type)return bad;
    const auto kind=nominal?semantic_named_kind::nominal_scalar:semantic_named_kind::intrinsic_alias;
    if(const auto* r=find(id))return r->kind==kind&&r->storage==storage?ok:bad;
    semantic_named_type r{};r.who=id;r.kind=kind;r.storage=storage;r.defined=true;return append_type(r);
}
std::uint64_t prepared_types::hash(semantic_type_ref t,semantic_derived_kind k,std::uint64_t p) noexcept{
    std::uint64_t x=p^(std::uint64_t{t.value()}<<32)^(static_cast<std::uint64_t>(k)*0x9e3779b97f4a7c15ull);
    x=(x^(x>>30))*0xbf58476d1ce4e5b9ull;x=(x^(x>>27))*0x94d049bb133111ebull;return x^(x>>31);
}
bool prepared_types::grow_derived_index() noexcept{
    try{if(derived_index.size()>(std::numeric_limits<std::size_t>::max)()/2)return false;std::vector<derived_slot> next(derived_index.empty()?8:derived_index.size()*2);for(std::size_t i=0;i<expressions.size();++i){const auto& e=expressions[i];const auto h=hash(e.child,e.kind,e.extent);auto p=static_cast<std::size_t>(h)&(next.size()-1);while(next[p].slot)p=(p+1)&(next.size()-1);next[p]={fingerprint(h),static_cast<std::uint32_t>(i+1)};}derived_index.swap(next);return true;}catch(...){return false;}
}
server_status prepared_types::derive(semantic_type_ref child,semantic_derived_kind kind,std::uint64_t extent,semantic_type_ref& out) noexcept{
    out={};if(kind>semantic_derived_kind::unbounded_array||!child||(kind==semantic_derived_kind::bounded_array?extent==0:extent!=0))return bad;
    const bool forward=child.kind()==semantic_type_kind::named&&who.contains(identity_ref::from_raw(0x80000000u|child.payload()))&&(cv(kind)||kind==semantic_derived_kind::pointer||reference(kind));
    if(!contains(child)&&!forward)return bad;
    auto unqualified=child;const semantic_derived* d=nullptr;while((d=derived(unqualified))&&cv(d->kind))unqualified=d->child;
    if((d&&reference(d->kind)&&(reference(kind)||array(kind)||kind==semantic_derived_kind::pointer))||(unqualified==intrinsic(semantic_intrinsic::void_type)&&(reference(kind)||array(kind))))return bad;
    const auto h=hash(child,kind,extent);const auto f=fingerprint(h);std::size_t p=0;
    if(!derived_index.empty()){p=static_cast<std::size_t>(h)&(derived_index.size()-1);while(derived_index[p].slot){const auto s=derived_index[p];const auto& e=expressions[s.slot-1];if(s.fingerprint==f&&e.child==child&&e.kind==kind&&e.extent==extent){out=semantic_type_ref{semantic_type_kind::derived,s.slot};return ok;}p=(p+1)&(derived_index.size()-1);}}
    try{if(!reserve_append(expressions,1))return fail;if(expressions.size()>=derived_index.size()/2){if(!grow_derived_index())return fail;p=static_cast<std::size_t>(h)&(derived_index.size()-1);while(derived_index[p].slot)p=(p+1)&(derived_index.size()-1);}expressions.push_back({extent,child,kind,{}});const auto slot=static_cast<std::uint32_t>(expressions.size());derived_index[p]={f,slot};out=semantic_type_ref{semantic_type_kind::derived,slot};return ok;}catch(...){return fail;}
}
server_status prepared_types::define_record(identity_ref id,semantic_record_kind kind,std::span<const semantic_member> m,std::span<const semantic_value> v,std::span<const semantic_base> b,bool polymorphic,std::uint16_t index) noexcept{
    const auto slot=record_slot(id);if(!slot||!valid_kind(kind)||(!v.empty()&&v.size()!=m.size())||(kind==semantic_record_kind::union_type&&(!b.empty()||polymorphic||index)))return bad;
    auto& r=records[slot-1];if(r.kind!=semantic_named_kind::record||!compatible(r.record_kind,kind))return bad;
    if(index){if(index>0x3fff||index>m.size())return bad;const auto* d=derived(m[index-1].type);if(!d||d->kind!=semantic_derived_kind::bounded_array)return bad;}
    for(std::size_t i=0;i<b.size();++i){const auto& base=b[i];const auto* t=find(base.who);if(!t||!t->defined||base.who==id||t->kind!=semantic_named_kind::record||t->record_kind==semantic_record_kind::union_type||!access(base.access)||base.flags>1||base.reserved)return bad;for(std::size_t j=0;j<i;++j)if(b[j].who==base.who)return bad;polymorphic=polymorphic||t->polymorphic;}
    std::size_t count=0;for(std::size_t i=0;i<m.size();++i){if(!names.contains(m[i].name)||!contains(m[i].type)||!access(m[i].access))return bad;const auto value=v.empty()?semantic_value{}:v[i];if(!valid_value(value))return bad;if(value!=semantic_value{})++count;}
    if(r.defined){if(r.record_kind!=kind||r.polymorphic!=polymorphic||r.index_member!=index||r.members.count!=m.size()||r.bases.count!=b.size())return bad;const auto old_m=members(id);const auto old_b=bases(id);for(std::size_t i=0;i<m.size();++i){if(old_m[i].name!=m[i].name||old_m[i].type!=m[i].type||old_m[i].access!=m[i].access||construction(id,static_cast<std::uint32_t>(i))!=(v.empty()?semantic_value{}:v[i]))return bad;}if(index&&!std::equal(old_m[index-1].origin,old_m[index-1].origin+3,m[index-1].origin))return bad;for(std::size_t i=0;i<b.size();++i)if(old_b[i].who!=b[i].who||old_b[i].access!=b[i].access||old_b[i].flags!=b[i].flags)return bad;return ok;}
    try{
        // The parser supplies temporary declaration-local spans, not borrowed
        // views of this repository. All allocations precede logical publication.
        if(!reserve_append(fields,m.size())||!reserve_append(member_index,m.size())||!reserve_append(parents,b.size())||!reserve_append(instructions,count))return fail;
        const auto start=member_index.size();for(std::size_t i=0;i<m.size();++i)member_index.push_back({m[i].name.value(),static_cast<std::uint32_t>(i)});
        auto first=member_index.begin()+static_cast<std::ptrdiff_t>(start);std::sort(first,member_index.end(),[](auto a,auto z){return a.name<z.name;});
        if(std::adjacent_find(first,member_index.end(),[](auto a,auto z){return a.name==z.name;})!=member_index.end()){member_index.resize(start);return bad;}
        r.members={static_cast<std::uint32_t>(fields.size()),static_cast<std::uint32_t>(m.size())};r.bases={static_cast<std::uint32_t>(parents.size()),static_cast<std::uint32_t>(b.size())};r.program={static_cast<std::uint32_t>(instructions.size()),static_cast<std::uint32_t>(count)};
        fields.insert(fields.end(),m.begin(),m.end());parents.insert(parents.end(),b.begin(),b.end());for(std::size_t i=0;i<v.size();++i)if(v[i]!=semantic_value{})instructions.push_back({static_cast<std::uint32_t>(i),v[i]});r.record_kind=kind;r.polymorphic=polymorphic;r.index_member=index;r.defined=true;return ok;
    }catch(...){return fail;}
}
std::size_t prepared_types::storage_bytes() const noexcept{return enum_scope_heads.capacity()*sizeof(std::uint32_t)+enum_scope_links.capacity()*sizeof(enum_scope_link)+enums.capacity()*sizeof(identity_ref)+locations.capacity()*sizeof(std::uint32_t)+records.capacity()*sizeof(semantic_named_type)+fields.capacity()*sizeof(semantic_member)+parents.capacity()*sizeof(semantic_base)+instructions.capacity()*sizeof(semantic_instruction)+member_index.capacity()*sizeof(member_slot)+expressions.capacity()*sizeof(semantic_derived)+derived_index.capacity()*sizeof(derived_slot);}
namespace {
bool enum_fits(semantic_intrinsic t,semantic_value v) noexcept {
    unsigned width=0;bool sign=false;
    switch(t){
    case semantic_intrinsic::bool_type:return v.bits()<=1;
    case semantic_intrinsic::char_type:case semantic_intrinsic::signed_char:sign=true;width=8;break;
    case semantic_intrinsic::unsigned_char:case semantic_intrinsic::char8_type:width=8;break;
    case semantic_intrinsic::signed_short:sign=true;width=16;break;
    case semantic_intrinsic::unsigned_short:case semantic_intrinsic::char16_type:width=16;break;
    case semantic_intrinsic::signed_int:sign=true;width=32;break;
    case semantic_intrinsic::unsigned_int:case semantic_intrinsic::char32_type:width=32;break;
    case semantic_intrinsic::signed_long:case semantic_intrinsic::signed_long_long:case semantic_intrinsic::wchar_type:sign=true;width=64;break;
    case semantic_intrinsic::unsigned_long:case semantic_intrinsic::unsigned_long_long:width=64;break;
    default:return false;
    }
    if(v.kind==semantic_value_kind::signed_integer&&(v.bits()>>63))return sign&&(width==64||v.bits()>=std::uint64_t{0}-(std::uint64_t{1}<<(width-1)));
    return (width==64&&!sign)||v.bits()<=((std::uint64_t{1}<<(width-(sign?1:0)))-1);
}
}
server_status prepared_types::define_enum(identity_ref id,semantic_intrinsic storage,bool scoped,bool fixed,bool body,std::span<const semantic_member> m,std::span<const semantic_value> v) noexcept {
    if(!who.contains(id)||id.kind()!=identity_kind::type||storage<semantic_intrinsic::bool_type||storage>semantic_intrinsic::unsigned_long_long||m.size()!=v.size()||(!body&&(!fixed||!m.empty())))return bad;
    for(std::size_t i=0;i<m.size();++i){if(!names.contains(m[i].name)||m[i].type!=intrinsic(storage)||!valid_value(v[i])||(v[i].kind!=semantic_value_kind::signed_integer&&v[i].kind!=semantic_value_kind::unsigned_integer)||!enum_fits(storage,v[i]))return bad;}
    const auto flags=static_cast<std::uint8_t>((scoped?1:0)|(fixed?2:0)|(body?4:0));
    const auto slot=record_slot(id);
    if(slot){const auto& r=records[slot-1];if(r.kind!=semantic_named_kind::enumeration||(r.enum_flags&3)!=(flags&3)||(fixed&&r.storage!=storage))return bad;if(!body)return ok;if(r.enum_flags&4){if(r.storage!=storage||r.members.count!=m.size())return bad;const auto old=members(id);for(std::size_t i=0;i<m.size();++i)if(old[i].name!=m[i].name||construction(id,static_cast<std::uint32_t>(i))!=v[i])return bad;return ok;}}
    try{
        identity_record enum_identity{};const bool add_scope=body&&!scoped;
        if(add_scope){
            if(!who.record(id,enum_identity)||!enum_identity.parent)return bad;
            if(!reserve_append(enum_scope_links,1))return fail;
            if(enum_identity.parent.slot()>=enum_scope_heads.size())enum_scope_heads.resize(static_cast<std::size_t>(enum_identity.parent.slot())+1);
        }
        // Declaration-local scratch; reject duplicates before publication.
        std::vector<member_slot> sorted;sorted.reserve(m.size());for(std::size_t i=0;i<m.size();++i)sorted.push_back({m[i].name.value(),static_cast<std::uint32_t>(i)});
        std::sort(sorted.begin(),sorted.end(),[](auto a,auto b){return a.name<b.name;});
        if(std::adjacent_find(sorted.begin(),sorted.end(),[](auto a,auto b){return a.name==b.name;})!=sorted.end())return bad;
        if(!reserve_append(fields,m.size())||!reserve_append(member_index,m.size())||!reserve_append(instructions,v.size())||(!slot&&!reserve_append(enums,1)))return fail;
        semantic_named_type r{};r.who=id;r.kind=semantic_named_kind::enumeration;r.storage=storage;r.defined=true;r.enum_flags=flags;
        r.members={static_cast<std::uint32_t>(fields.size()),static_cast<std::uint32_t>(m.size())};r.program={static_cast<std::uint32_t>(instructions.size()),static_cast<std::uint32_t>(v.size())};
        if(!slot){const auto st=append_type(r);if(!succeeded(st))return st;enums.push_back(id);}else records[slot-1]=r;
        fields.insert(fields.end(),m.begin(),m.end());member_index.insert(member_index.end(),sorted.begin(),sorted.end());for(std::size_t i=0;i<v.size();++i)instructions.push_back({static_cast<std::uint32_t>(i),v[i]});if(add_scope){auto& head=enum_scope_heads[enum_identity.parent.slot()];enum_scope_links.push_back({id,head});head=static_cast<std::uint32_t>(enum_scope_links.size());}return ok;
    }catch(...){return fail;}
}
bool prepared_types::enum_constant(identity_ref scope,string_id name,bool qualified,identity_ref& owner,semantic_value& value) const noexcept {
    owner={};value={};
    if(qualified){const auto* r=find(scope);if(!r||r->kind!=semantic_named_kind::enumeration||!(r->enum_flags&4))return false;
        const auto i=find_member(scope,name);if(i==no_member)return false;owner=scope;value=construction(scope,i);return true;}
    if(enum_scope_links.empty())return false;
    for(auto current=scope;current;){identity_ref found{};semantic_value candidate{};
        if(current.slot()<enum_scope_heads.size()&&who.contains(current)){
            for(auto link=enum_scope_heads[current.slot()];link;link=enum_scope_links[link-1].next){const auto id=enum_scope_links[link-1].who;
                const auto i=find_member(id,name);if(i==no_member)continue;if(found)return false;found=id;candidate=construction(id,i);}
        }
        if(found){owner=found;value=candidate;return true;}if(current==who.root())break;
        identity_record rec;if(!who.record(current,rec))break;current=rec.parent;
    }return false;
}
bool prepared_types::normalize_enum_constant(semantic_type_ref target,identity_ref owner,semantic_value value) const noexcept {
    if(enums.empty())return !owner;
    while(const auto* d=derived(target)){if(!cv(d->kind))break;target=d->child;}
    const auto* dest=target.kind()==semantic_type_kind::named?find(identity_ref::from_raw(0x80000000u|target.payload())):nullptr;
    if(!owner)return !dest||dest->kind!=semantic_named_kind::enumeration||value.kind==semantic_value_kind::zero;
    const auto* source=find(owner);if(!source||source->kind!=semantic_named_kind::enumeration||!(source->enum_flags&4)||(value.kind!=semantic_value_kind::signed_integer&&value.kind!=semantic_value_kind::unsigned_integer))return false;
    return dest&&dest->kind==semantic_named_kind::enumeration?dest->who==owner:!(source->enum_flags&1);
}
}
