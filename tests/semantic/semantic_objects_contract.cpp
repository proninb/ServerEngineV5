// Exact common operation sequence, compiled against V4 only in the separate oracle.
#ifdef V5_TYPE_REFERENCE
#include "project/graph/graph.hpp"
#include "project/parser/enum_constants.hpp"
#else
#include "project/semantic/semantic_objects.hpp"
#endif
#include <array>
#include <iostream>
#include <stdexcept>
#include <string>
using namespace cw::server;
#ifdef V5_TYPE_REFERENCE
using ref=type_ref;using intr=intrinsic_type;using dk=derived_type_kind;using member=member_record;using base=base_record;using value=construction_value;using vk=construction_kind;using step=endpoint_path_step;using sk=endpoint_path_step_kind;
struct domain {
    graph types;const identity_space& ids;
    domain(const string_table&,const identity_space& i):ids(i){}
    ref intrinsic(intr i){return types.intrinsic(i);}ref named(identity_ref i){return types.named(i);}
    server_status derive(ref t,dk k,std::uint64_t n,ref& o){return types.derive(t,k,n,o);}
    server_status record(identity_ref id,std::span<const member> m,std::span<const base> b){type_handle h;auto s=types.declare_record(id,graph_record_kind::struct_type,h);return succeeded(s)?types.define_resolved_record(h,graph_record_kind::struct_type,m,{},b,false):s;}
    server_status enumeration(identity_ref id,intr i,bool sc,bool f,bool body,std::span<const member> m,std::span<const value> v){type_handle h;return types.define_enum(id,i,sc,f,body,m,v,h);}
    bool constant(identity_ref scope,string_id n,bool q,identity_ref& owner,value& v){v={};owner={};if(!enum_constant(types,ids,scope,n,v,q))return false;owner=identity_ref::from_raw(v.operand);v.operand=0;return true;}
    bool normalize(ref t,identity_ref owner,value v){v.operand=owner.value();return normalize_enum_constant(types,t,v);}
    server_status object(identity_ref i,ref t,std::uint32_t f,value v,std::uint32_t& out){object_handle h;auto s=types.add_resolved_object(i,t,h,f,v);out=h.value();return s;}
    value construction(identity_ref i){value v;if(!types.construction(types.find_object(i),v))throw std::runtime_error("V4 object construction");return v;}
    server_status path(ref r,std::span<const step> s,std::uint32_t& out,ref& v){endpoint_path_handle h;auto st=types.intern_endpoint_path(r,s,h,&v);out=h.value();return st;}
    server_status init(identity_ref i,std::uint32_t endpoint,ref t,value v,bool& replaced){return types.add_resolved_initialization({i,endpoint_ref::from_raw(endpoint)},t,v,replaced);}
    void projection(){for(const auto& w:types.initialization_entries())std::cout<<"I "<<w.target.object.value()<<' '<<w.target.member.value()<<' '<<static_cast<unsigned>(w.value.kind)<<' '<<w.value.bits()<<' '<<w.value.operand<<'\n';}
};
#else
using ref=semantic_type_ref;using intr=semantic_intrinsic;using dk=semantic_derived_kind;using member=semantic_member;using base=semantic_base;using value=semantic_value;using vk=semantic_value_kind;using step=semantic_step;using sk=semantic_step_kind;
struct domain {
    prepared_types types;semantic_objects objects;
    domain(const string_table& s,const identity_space& i):types(s,i),objects(types,i){}
    ref intrinsic(intr i){return types.intrinsic(i);}ref named(identity_ref i){return types.named(i);}
    server_status derive(ref t,dk k,std::uint64_t n,ref& o){return types.derive(t,k,n,o);}
    server_status record(identity_ref id,std::span<const member> m,std::span<const base> b){auto s=types.declare_record(id,semantic_record_kind::structure);return succeeded(s)?types.define_record(id,semantic_record_kind::structure,m,{},b):s;}
    server_status enumeration(identity_ref id,intr i,bool sc,bool f,bool body,std::span<const member> m,std::span<const value> v){return types.define_enum(id,i,sc,f,body,m,v);}
    bool constant(identity_ref scope,string_id n,bool q,identity_ref& owner,value& v){return types.enum_constant(scope,n,q,owner,v);}
    bool normalize(ref t,identity_ref owner,value v){return types.normalize_enum_constant(t,owner,v);}
    server_status object(identity_ref i,ref t,std::uint32_t f,value v,std::uint32_t& out){return objects.add_object(i,t,f,v,out);}
    value construction(identity_ref i){return objects.construction(objects.find_object(i));}
    server_status path(ref r,std::span<const step> s,std::uint32_t& out,ref& v){return objects.intern_path(r,s,out,v);}
    server_status init(identity_ref i,std::uint32_t endpoint,ref,value v,bool& replaced){return objects.initialize({i,(endpoint>>30)==1?semantic_endpoint_ref::path(endpoint&0x3fffffffu):semantic_endpoint_ref::member(endpoint)},v,replaced);}
    void projection(){for(const auto& w:objects.initializations())std::cout<<"I "<<w.target.object.value()<<' '<<w.target.member.value()<<' '<<static_cast<unsigned>(w.value.kind)<<' '<<w.value.bits()<<' '<<w.value.operand<<'\n';}
};
#endif
int main(){try{
    string_table strings;identity_space ids(strings);domain d(strings,ids);unsigned checks=0;
    auto require=[&](bool b,const char* l){++checks;if(!b)throw std::runtime_error(l);};
    auto status=[&](const char* l,server_status s,bool expected){require(succeeded(s)==expected,l);std::cout<<"S "<<l<<' '<<static_cast<unsigned>(s)<<'\n';};
    auto str=[&](std::string_view x){string_id s;require(succeeded(strings.intern(x,s)),"string");return s;};
    auto id=[&](std::string_view x,identity_kind k=identity_kind::type,identity_ref parent={}){identity_ref i;require(succeeded(ids.resolve(parent?parent:ids.root(),str(x),k,i)),"identity");return i;};
    auto u=[](std::uint64_t x){return value::constant(vk::unsigned_integer,x);};
    const auto en=id("Mode"),other=id("Other"),plain=id("Plain"),scope=id("N",identity_kind::namespace_scope),nested=id("Nested",identity_kind::type,scope);
    const auto red=str("Red"),blue=str("Blue");const auto byte=d.intrinsic(intr::unsigned_char),integer=d.intrinsic(intr::signed_int),ch=d.intrinsic(intr::char_type);
    const std::array<member,2> names{{{red,byte},{blue,byte}}};const std::array<value,2> vals{{u(0),u(255)}};
    status("forward",d.enumeration(en,intr::unsigned_char,true,true,false,{},{}),true);
    identity_ref owner;value v;require(!d.constant(en,red,true,owner,v),"forward no values");
    status("body",d.enumeration(en,intr::unsigned_char,true,true,true,names,vals),true);
    status("repeat",d.enumeration(en,intr::unsigned_char,true,true,true,names,vals),true);
    status("forward-after-body",d.enumeration(en,intr::unsigned_char,true,true,false,{},{}),true);
    status("scope-conflict",d.enumeration(en,intr::unsigned_char,false,true,true,names,vals),false);
    auto wrong=vals;wrong[1]=u(256);status("overflow",d.enumeration(other,intr::unsigned_char,true,true,true,names,wrong),false);
    wrong[1]=u(1);status("different-body",d.enumeration(en,intr::unsigned_char,true,true,true,names,wrong),false);
    auto dup=names;dup[1]=dup[0];status("duplicate-enumerator",d.enumeration(other,intr::unsigned_char,true,true,true,dup,vals),false);
    status("other",d.enumeration(other,intr::unsigned_char,true,true,true,names,vals),true);
    status("plain",d.enumeration(plain,intr::unsigned_char,false,false,true,names,vals),true);
    status("nested",d.enumeration(nested,intr::unsigned_char,false,false,true,names,vals),true);
    auto lookup=[&](const char* l,identity_ref s,string_id n,bool q,bool expected,identity_ref wanted={}){bool found=d.constant(s,n,q,owner,v);require(found==expected,l);if(found){require(owner==wanted,"enum owner");std::cout<<"E "<<l<<' '<<owner.value()<<' '<<v.bits()<<'\n';}else std::cout<<"E "<<l<<" absent\n";};
    lookup("qualified",en,blue,true,true,en);require(v.bits()==255,"enum value");require(d.normalize(d.named(en),owner,v)&&!d.normalize(d.named(other),owner,v)&&!d.normalize(integer,owner,v),"scoped enum normalization");
    lookup("unqualified",ids.root(),red,false,true,plain);require(d.normalize(integer,owner,v),"plain to integer");lookup("nested",scope,blue,false,true,nested);lookup("qualified-scope",scope,red,true,false);
    const auto collision=id("Collision");status("collision",d.enumeration(collision,intr::unsigned_char,false,false,true,names,vals),true);lookup("ambiguous",ids.root(),red,false,false);
    require(!d.normalize(d.named(en),{},u(0))&&d.normalize(d.named(en),{},value{}),"literal versus enum zero");
    const auto b=id("Base"),r=id("Record"),second=id("Second");ref arr,ptr,cv,big;
    status("array",d.derive(ch,dk::bounded_array,8,arr),true);status("pointer",d.derive(integer,dk::pointer,0,ptr),true);status("cv",d.derive(integer,dk::const_qualified,0,cv),true);status("big",d.derive(integer,dk::bounded_array,4096,big),true);
    const std::array<member,3> bm{{{str("data"),arr},{str("num"),integer},{str("pointer"),ptr}}};
    status("base",d.record(b,bm,{}),true);const std::array<base,1> bases{{{b}}};const std::array<member,2> rm{{{str("frozen"),cv},{str("large"),big}}};status("record",d.record(r,rm,bases),true);status("second",d.record(second,rm,bases),true);
    const auto object=id("static",identity_kind::object),obj2=id("another",identity_kind::object),obj3=id("value",identity_kind::object);std::uint32_t os=0;
    status("static",d.object(object,d.named(r),0x80000000u,{},os),true);require(os==1,"first slot");status("duplicate-static",d.object(object,d.named(r),0x80000000u,{},os),true);require(os==1,"same slot");status("object-conflict",d.object(object,d.named(second),0x80000000u,{},os),false);status("object2",d.object(obj2,d.named(second),0,{},os),true);require(os==2,"second slot");status("static-value",d.object(obj3,integer,0xc0000000u,u(17),os),true);require(d.construction(obj3)==u(17),"static initial");
    auto path=[&](const char* l,ref root,std::span<const step> s,bool expected,ref expected_type={}){std::uint32_t p=0;ref t;auto st=d.path(root,s,p,t);status(l,st,expected);if(expected)require(p&&t==expected_type,"path result");else require(!p&&!t,"failed path output");std::cout<<"P "<<l<<' '<<p<<' '<<t.value()<<'\n';return p;};
    const std::array<step,3> cpath{{{0,sk::base,{}},{0,sk::member,{}},{3,sk::array_index,{}}}};
    auto p=path("base-char",d.named(r),cpath,true,ch);require(path("repeat-path",d.named(r),cpath,true,ch)==p,"canonical path reuse");require(path("different-root",d.named(second),cpath,true,ch)!=p,"root part of key");auto invalid=cpath;invalid[2].value=8;path("array-bound",d.named(r),invalid,false);invalid=cpath;invalid[0].value=1;path("base-bound",d.named(r),invalid,false);invalid=cpath;invalid[1].reserved[0]=1;path("reserved",d.named(r),invalid,false);
    const std::array<step,3> deref{{{0,sk::base,{}},{2,sk::member,{}},{0,sk::dereference,{}}}};path("pointer",d.named(r),deref,true,integer);
    auto write=[&](const char* l,identity_ref target,std::uint32_t endpoint,ref t,value x,bool expected,bool replace){bool replaced=false;status(l,d.init(target,endpoint,t,x,replaced),expected);require(replaced==replace,"replacement flag");};
    const auto ep=0x40000000u|p;write("initial",object,ep,ch,u(65),true,false);write("replace",object,ep,ch,u(66),true,true);
    // Separate byte patch target, disjoint writes merge; overlapping writes report replacement.
    auto cp=cpath;cp[2].value=0;auto patch=0x40000000u|path("patch",d.named(r),cp,true,ch);write("patch1",object,patch,ch,{65,0,1,vk::byte_patch},true,false);write("patch2",object,patch,ch,{66u<<8,0,2,vk::byte_patch},true,false);write("patch3",object,patch,ch,{67,0,1,vk::byte_patch},true,true);
    std::uint32_t previous=0;
    for(std::uint64_t j=0;j<4096;++j){const std::array<step,2> s{{{1,sk::member,{}},{j,sk::array_index,{}}}};std::uint32_t first=0,again=0;ref t,t2;require(succeeded(d.path(d.named(r),s,first,t))&&t==integer&&first>previous,"path growth");require(succeeded(d.path(d.named(r),s,again,t2))&&again==first&&t2==t,"path canonical");previous=first;bool replaced=false;require(succeeded(d.init(object,0x40000000u|first,t,u(j),replaced))&&!replaced,"init growth");std::cout<<"G "<<j<<' '<<first<<' '<<t.value()<<'\n';}
    // Whole-object scalar, direct-member and per-WHO writes to one shared typed path.
    auto whole=path("whole-scalar",integer,{},true,integer);write("whole-scalar-write",obj3,0x40000000u|whole,integer,u(19),true,false);
    const auto direct=id("base_object",identity_kind::object);status("base-object",d.object(direct,d.named(b),0,{},os),true);write("direct-member",direct,1,integer,u(41),true,false);
    const auto static_scope=id("RootStatic",identity_kind::namespace_scope);const auto static2=id("static",identity_kind::object,static_scope);
    status("static-scope",d.object(static2,d.named(r),0x80000000u,{},os),true);require(os==5,"different static scope WHO");write("scoped-static",static2,ep,ch,u(67),true,false);
    for(std::uint32_t j=0;j<2048;++j){const auto i=id("item"+std::to_string(j),identity_kind::object);std::uint32_t first=0,again=0;require(succeeded(d.object(i,d.named(r),0,{},first))&&first==j+6,"object growth");require(succeeded(d.object(i,d.named(r),0,{},again))&&again==first,"object canonical slot");bool replaced=false;require(succeeded(d.init(i,ep,ch,u(j%128),replaced))&&!replaced,"per-WHO write");std::cout<<"O "<<i.value()<<' '<<first<<' '<<ep<<'\n';}
    d.projection();
#ifndef V5_TYPE_REFERENCE
    bool replaced=false;require(!succeeded(d.objects.initialize({obj2,semantic_endpoint_ref::path(p)},u(1),replaced)),"wrong root rejected");require(!succeeded(d.objects.initialize({object,semantic_endpoint_ref::member(0)},u(1),replaced)),"const target rejected");require(d.objects.path_count()==4101&&d.objects.initializations().size()==6149&&d.objects.object_count()==2053,"exact path and write counts");std::cerr<<"STORAGE "<<d.types.storage_bytes()<<' '<<d.objects.storage_bytes()<<'\n';
#endif
    std::cerr<<"CHECKS "<<checks<<'\n';return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}
