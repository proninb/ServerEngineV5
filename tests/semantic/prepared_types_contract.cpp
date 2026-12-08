// Same operation sequence against original V4 Graph or native V5 type destination.
#ifdef V5_TYPE_REFERENCE
#include "project/graph/graph.hpp"
#else
#include "project/semantic/prepared_types.hpp"
#endif
#include <array>
#include <bit>
#include <iostream>
#include <stdexcept>
#include <string>
using namespace cw::server;
#ifdef V5_TYPE_REFERENCE
using ref=type_ref;using intr=intrinsic_type;using dk=derived_type_kind;using rk=graph_record_kind;using member=member_record;using base=base_record;using value=construction_value;using vk=construction_kind;
constexpr auto structure=rk::struct_type;
struct domain {
    graph model;
    domain(const string_table&,const identity_space&){}
    ref intrinsic(intr i){return model.intrinsic(i);}ref named(identity_ref i){return model.named(i);}
    server_status declare_record(identity_ref i,rk k){type_handle h;return model.declare_record(i,k,h);}
    server_status define_scalar(identity_ref i,intr t,bool n){type_handle h;return model.define_intrinsic_alias(i,t,h,n);}
    server_status derive(ref t,dk k,std::uint64_t p,ref& o){return model.derive(t,k,p,o);}
    server_status define_record(identity_ref i,rk k,std::span<const member> m,std::span<const value> v,std::span<const base> b,bool poly=false,std::uint16_t index=0){return model.define_resolved_record(model.find_type(i),k,m,v,b,poly,index);}
    std::span<const member> members(identity_ref i){return model.members(model.find_type(i));}
    std::span<const base> bases(identity_ref i){return model.bases(model.find_type(i));}
    std::uint32_t find_member(identity_ref i,string_id n){return model.find_member(model.find_type(i),n).value();}
    value construction(identity_ref i,string_id n){const auto h=model.find_type(i);const auto* p=model.construction(h,model.find_member(h,n));if(!p)throw std::runtime_error("missing V4 construction");return *p;}
    bool poly(identity_ref i){return model.polymorphic(model.find_type(i));}
};
#else
using ref=semantic_type_ref;using intr=semantic_intrinsic;using dk=semantic_derived_kind;using rk=semantic_record_kind;using member=semantic_member;using base=semantic_base;using value=semantic_value;using vk=semantic_value_kind;
constexpr auto structure=rk::structure;
struct domain {
    prepared_types model;
    domain(const string_table& s,const identity_space& i):model(s,i){}
    ref intrinsic(intr i){return model.intrinsic(i);}ref named(identity_ref i){return model.named(i);}
    server_status declare_record(identity_ref i,rk k){return model.declare_record(i,k);}
    server_status define_scalar(identity_ref i,intr t,bool n){return model.define_scalar(i,t,n);}
    server_status derive(ref t,dk k,std::uint64_t p,ref& o){return model.derive(t,k,p,o);}
    server_status define_record(identity_ref i,rk k,std::span<const member> m,std::span<const value> v,std::span<const base> b,bool poly=false,std::uint16_t index=0){return model.define_record(i,k,m,v,b,poly,index);}
    std::span<const member> members(identity_ref i){return model.members(i);}
    std::span<const base> bases(identity_ref i){return model.bases(i);}
    std::uint32_t find_member(identity_ref i,string_id n){return model.find_member(i,n);}
    value construction(identity_ref i,string_id n){return model.construction(i,model.find_member(i,n));}
    bool poly(identity_ref i){return model.find(i)->polymorphic;}
};
#endif
int main(){try{
    string_table strings;identity_space ids(strings);domain d(strings,ids);
    unsigned checks=0;
    auto require=[&](bool b,const char* label){++checks;if(!b)throw std::runtime_error(label);};
    auto status=[&](const char* label,server_status actual,bool expected){require(succeeded(actual)==expected,label);std::cout<<"S "<<label<<' '<<static_cast<int>(actual)<<'\n';};
    auto str=[&](std::string_view s){string_id out;require(succeeded(strings.intern(s,out)),"intern");return out;};
    auto identity=[&](std::string_view s){identity_ref out;require(succeeded(ids.resolve(ids.root(),str(s),identity_kind::type,out)),"identity");return out;};
    const auto root=identity("BASE"),derived=identity("DERIVED"),alias=identity("PLC_INT"),alias2=identity("OTHER_INT"),u=identity("U");
    const auto field=str("out"),in=str("in"),n=str("number"),a=str("array"),missing=str("missing");
    const auto integer=d.intrinsic(intr::signed_int),real=d.intrinsic(intr::float_type),void_t=d.intrinsic(intr::void_type);
    ref r,p,arr,cv,invalid;
    status("declare-base",d.declare_record(root,structure),true);
    status("declare-class-compatible",d.declare_record(root,rk::class_type),true);
    status("declare-union-conflict",d.declare_record(root,rk::union_type),false);
    status("derive-self-pointer",d.derive(d.named(root),dk::pointer,0,p),true);
    status("derive-ref",d.derive(real,dk::lvalue_reference,0,r),true);
    status("derive-array",d.derive(integer,dk::bounded_array,3,arr),true);
    status("derive-cv",d.derive(real,dk::const_qualified,0,cv),true);
    status("derive-void-ref",d.derive(void_t,dk::lvalue_reference,0,invalid),false);
    status("derive-pointer-to-ref",d.derive(r,dk::pointer,0,invalid),false);
    status("derive-bad-array",d.derive(integer,dk::bounded_array,0,invalid),false);
    status("derive-bad-payload",d.derive(integer,dk::pointer,2,invalid),false);
    status("define-alias",d.define_scalar(alias,intr::signed_int,true),true);
    status("define-other-alias",d.define_scalar(alias2,intr::signed_int,false),true);
    status("alias-repeat",d.define_scalar(alias,intr::signed_int,true),true);
    status("alias-conflict",d.define_scalar(alias,intr::unsigned_int,true),false);
    status("alias-kind-conflict",d.define_scalar(alias,intr::signed_int,false),false);
    require(d.named(alias)!=d.named(alias2)&&d.named(alias)!=integer,"nominal identity separate");
    std::cout<<"REF "<<p.value()<<' '<<r.value()<<' '<<arr.value()<<' '<<cv.value()<<' '<<d.named(alias).value()<<' '<<d.named(alias2).value()<<'\n';
    const std::array<member,3> m{{{field,real},{in,r},{n,integer}}};
    const std::array<value,3> v{{{}, {0,0,1,vk::member_binding},value::constant(vk::signed_integer,std::uint64_t(-7))}};
    status("define-base",d.define_record(root,structure,m,v,{},true),true);
    status("repeat-base",d.define_record(root,structure,m,v,{},true),true);
    auto wrong=v;wrong[2]=value::constant(vk::unsigned_integer,2);
    status("conflicting-default",d.define_record(root,structure,m,wrong,{},true),false);
    status("declare-derived",d.declare_record(derived,structure),true);
    const std::array<member,1> dm{{{a,arr}}};const std::array<base,1> parents{{{root}}};
    status("define-derived",d.define_record(derived,structure,dm,{},parents,false,1),true);
    status("repeat-derived",d.define_record(derived,structure,dm,{},parents,false,1),true);
    require(d.poly(derived),"inherited polymorphism");
    status("declare-union",d.declare_record(u,rk::union_type),true);
    status("union-base",d.define_record(u,rk::union_type,dm,{},parents),false);
    const std::array<base,2> repeated{{{root},{root}}};
    status("duplicate-base",d.define_record(derived,structure,dm,{},repeated),false);
    for(const auto id:{root,derived}){std::cout<<"TYPE "<<id.value()<<' '<<d.members(id).size()<<' '<<d.bases(id).size()<<' '<<d.poly(id)<<'\n';for(const auto& mem:d.members(id)){auto val=d.construction(id,mem.name);std::cout<<"M "<<mem.name.value()<<' '<<mem.type.value()<<' '<<d.find_member(id,mem.name)<<' '<<static_cast<unsigned>(val.kind)<<' '<<val.bits()<<' '<<val.operand<<'\n';}for(const auto& b:d.bases(id)){
#ifdef V5_TYPE_REFERENCE
        std::cout<<"B "<<b.type.value()<<'\n';
#else
        std::cout<<"B "<<b.who.value()<<'\n';
#endif
    }}
    require(d.find_member(root,field)==0&&d.find_member(root,in)==1&&d.find_member(root,missing)==0xffffffffu,"member lookup");
    for(std::uint64_t i=1;i<=20000;++i){ref first,again;require(succeeded(d.derive(integer,dk::bounded_array,i,first)),"grow derived");require(succeeded(d.derive(integer,dk::bounded_array,i,again))&&again==first,"canonical reuse");std::cout<<"A "<<i<<' '<<first.value()<<'\n';}
#ifndef V5_TYPE_REFERENCE
    // A sparse zero program, 2 nonzero instructions, independent base array.
    require(d.model.program_count()==2,"sparse program");require(d.model.member_count()==4,"member count");
    require(d.model.program(root).size()==2&&d.model.program(derived).empty(),"type programs");
    const auto s=d.model.size();const auto dcount=d.model.derived_count();
    require(!succeeded(d.model.declare_record(ids.root(),structure))&&d.model.size()==s,"invalid WHO");
    require(d.model.derived_count()==dcount,"no growth on invalid");
    const auto duplicate=identity("DUP");require(succeeded(d.model.declare_record(duplicate,structure)),"declare duplicate");const std::array<member,2> dup{{{field,integer},{field,real}}};require(!succeeded(d.model.define_record(duplicate,structure,dup,{},{}))&&!d.model.find(duplicate)->defined&&d.model.member_count()==4,"duplicate member rejected without publication");
    // Source can append types without mutating previous definitions.
    const auto late=identity("LATE");require(succeeded(d.model.declare_record(late,structure))&&succeeded(d.model.define_record(late,structure,{},{},{})),"append extension");require(d.model.find_member(root,in)==1&&d.model.construction(root,1)==v[1],"existing stable");
    std::cerr<<"NATIVE_STORAGE_BYTES "<<d.model.storage_bytes()<<'\n';
#endif
    std::cerr<<"CHECKS "<<checks<<'\n';return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}
