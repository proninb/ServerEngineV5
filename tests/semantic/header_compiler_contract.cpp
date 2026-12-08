#include "project/semantic/header_compiler.hpp"
#include "filesystem_path.hpp"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
namespace {
using namespace cw::server;namespace fs=std::filesystem;
constexpr operation_id op{101};
void require(bool b,const char* detail){if(!b)throw std::runtime_error(detail);}
fs::path path(const char* s){fs::path p;require(filesystem_path_from_utf8(s,p)==filesystem_path_result::success,"UTF8 path");return p;}
void put(const fs::path& p,std::string_view text){std::ofstream out(p,std::ios::binary|std::ios::trunc);out<<text;require(bool(out),"fixture write");}
struct rows {std::vector<std::string> data;template<class... T>void add(const T&... values){std::ostringstream s;((s<<values),...);data.push_back(s.str());}void write(){std::sort(data.begin(),data.end());for(const auto& r:data)std::cout<<r<<'\n';}};
std::string who_name(const header_compilation& m,identity_ref who){if(who==m.identities.root())return {};identity_record r;require(m.identities.record(who,r),"WHO record");return who_name(m,r.parent)+"/"+std::string(m.strings.get(r.name));}
std::string shape(const header_compilation& m,semantic_type_ref t){switch(t.kind()){
    case semantic_type_kind::intrinsic:return "i"+std::to_string(t.payload());
    case semantic_type_kind::named:return "n"+who_name(m,identity_ref::from_raw(0x80000000u|t.payload()));
    case semantic_type_kind::derived:{const auto* d=m.types.derived(t);require(d!=nullptr,"derived");return "d"+std::to_string(static_cast<unsigned>(d->kind))+":"+std::to_string(d->extent)+"("+shape(m,d->child)+")";}
    default:throw std::runtime_error("invalid type");}}
std::string operand(const header_compilation& m,semantic_value v){return v.kind==semantic_value_kind::object_binding?who_name(m,identity_ref::from_raw(v.operand)):std::to_string(v.operand);}
std::string constructor_path(const header_compilation& m,identity_ref owner,std::uint32_t slot){
    std::string out;auto type=m.types.named(owner);for(const auto& step:m.objects.steps(slot)){
        const auto who=identity_ref::from_raw(0x80000000u|type.payload());
        if(step.kind==semantic_step_kind::member){const auto fields=m.types.members(who);require(step.value<fields.size(),"path member");const auto& field=fields[static_cast<std::size_t>(step.value)];if(!out.empty())out+='.';out+=m.strings.get(field.name);type=field.type;}
        else if(step.kind==semantic_step_kind::base){const auto bases=m.types.bases(who);require(step.value<bases.size(),"path base");type=m.types.named(bases[static_cast<std::size_t>(step.value)].who);}
        else if(step.kind==semantic_step_kind::array_index){const auto* d=m.types.derived(type);require(d&&step.value<d->extent,"path array");out+='[';out+=std::to_string(step.value);out+=']';type=d->child;}
        else throw std::runtime_error("unsupported constructor projection step");
    }return out;
}
void project(const header_compilation& m){rows r;for(std::uint32_t slot=1;slot<=m.identities.size();++slot){const auto id=m.identities.at_slot(slot);if(id.kind()==identity_kind::type){const auto* t=m.types.find(id);if(!t)continue;const auto n=who_name(m,id);r.add("T ",n," ",static_cast<unsigned>(t->kind)," ",static_cast<unsigned>(t->record_kind)," ",unsigned(t->defined)," ",unsigned(t->polymorphic)," ",static_cast<unsigned>(t->storage)," ",unsigned(t->enum_flags)," ",t->index_member);
        std::size_t i=0;for(const auto& b:m.types.bases(id))r.add("B ",n," ",i++," ",who_name(m,b.who)," ",static_cast<unsigned>(b.access)," ",unsigned(b.flags));i=0;for(const auto& field:m.types.members(id)){const auto v=m.types.construction(id,static_cast<std::uint32_t>(i));r.add("M ",n," ",i++," ",m.strings.get(field.name)," ",shape(m,field.type)," ",static_cast<unsigned>(field.access)," ",static_cast<unsigned>(v.kind)," ",v.bits()," ",operand(m,v));}
    }else if(id.kind()==identity_kind::object){const auto object=m.objects.find_object(id);const auto* t=m.objects.object(object);if(!t)continue;const auto v=m.objects.construction(object);r.add("O ",who_name(m,id)," ",shape(m,t->type)," ",t->state&0xc0000000u," ",static_cast<unsigned>(v.kind)," ",v.bits()," ",operand(m,v));}}
    for(const auto& [raw,program]:m.path_programs){const auto id=identity_ref::from_raw(raw);for(const auto& instruction:program)r.add("C ",who_name(m,id)," ",constructor_path(m,id,instruction.path)," ",static_cast<unsigned>(instruction.value.kind)," ",instruction.value.bits()," ",operand(m,instruction.value));}
    for(const auto& w:m.warnings)r.add("W ",w.location.file.value()," ",w.location.range.offset," ",w.location.range.length," Repeated identical using alias declaration");r.write();}
void require_stage(server_status status, const diagnostic_collection& d, const char* stage){
    if(succeeded(status))return;
    std::cerr<<stage<<" status="<<static_cast<unsigned>(status)<<'\n';
    for(const auto& entry:d.records())std::cerr<<"DIAGNOSTIC "<<entry.id.value()<<" "<<entry.detail<<'\n';
    throw std::runtime_error(stage);
}
struct frontend {project_configuration c;frontend_physical p;frontend_contextual f;diagnostic_collection d;explicit frontend(const fs::path& manifest){require_stage(compose_project_configuration(manifest,op,d,c),d,"compose");require_stage(prepare_frontend_physical(c,op,d,p,1),d,"physical");require_stage(prepare_frontend_contextual(c,p,op,d,f),d,"contextual");}};
void prepare_only(const fs::path& manifest){frontend f(manifest);require(f.d.empty(),"unexpected frontend diagnostic");std::cout<<"HEADER_FIXTURE_FRONTEND_PASS\n";}

void compile(const fs::path& manifest){frontend f(manifest);std::unique_ptr<header_compilation> out;auto st=compile_headers(f.c,f.p,f.f,op,f.d,out);if(!succeeded(st)){require(!out,"failed model was published");for(const auto& d:f.d.records())std::cout<<"E "<<d.id.value()<<" "<<d.detail<<'\n';if(f.d.empty())throw std::runtime_error("missing diagnostic");return;}require(out&&f.d.empty(),"success without model or unexpected diagnostics");for(auto id:f.c.headers())std::cout<<"F "<<id.value()<<'\n';project(*out);}
void contract(){const auto dir=fs::current_path()/"header-compiler-contract";require(fs::create_directory(dir),"fixture exists");struct cleanup{fs::path p;~cleanup(){std::error_code ec;fs::remove_all(p,ec);}} guard{dir};
    const auto manifest=dir/"project.json";put(manifest,R"({"version":1,"name":"Root","project":[{"name":"A","type":"header","path":"A.h"},{"name":"B","type":"header","path":"B.h"},{"name":"S","type":"source","path":"S.page"}],"preprocessor":{"predefines":[]}})");
    put(dir/"A.h","namespace N { typedef unsigned short U; using Nominal = int; using Ptr = int*; enum class E : unsigned char { A=1, B }; static float initial=0.1f; struct Forward; struct Base { U x; }; }\n");
    put(dir/"B.h","namespace N { struct Forward { Forward* next; }; static float initial=0.1f; struct Data : Base { float& ref = local; float local=0.1f; float& ext=initial; Nominal i; Ptr p; E e=E::B; int values[2*3]; int (&array_ref)[6]; }; }\n");
    // This is deliberately not valid Source semantics; Header never consumes it.
    put(dir/"S.page","Unknown object;\n");
    frontend f(manifest);std::unique_ptr<header_compilation> m;require(succeeded(compile_headers(f.c,f.p,f.f,op,f.d,m)),"compile headers");require(m&&m->types.size()==6&&m->objects.object_count()==2,"type and static domain counts");auto name=[&](identity_ref scope,std::string_view s,identity_kind k){return m->identities.find(scope,m->strings.find(s),k);};const auto ns=name(m->identities.root(),"N",identity_kind::namespace_scope);const auto data=name(ns,"Data",identity_kind::type);require(bool(data),"Data WHO");const auto fields=m->types.members(data);require(fields.size()==8,"members");require(m->types.construction(data,0).kind==semantic_value_kind::member_binding&&m->types.construction(data,0).operand==2,"forward local binding");require(m->types.construction(data,1).bits()==0x3fb99999a0000000ULL,"Header float rounding");require(m->types.construction(data,2).kind==semantic_value_kind::object_binding,"static binding");require(m->types.construction(data,5).bits()==2,"enum default");const auto* array=m->types.derived(fields[6].type);require(array&&array->extent==6,"array expression");require(m->types.bases(data).size()==1,"base");require(bool(m->alias(name(ns,"Ptr",identity_kind::type))),"alias reuse");
    put(dir/"B.h","namespace N { struct Bad : Base { unsigned short& in=x; }; }\n");frontend bad(manifest);auto* sentinel=m.get();require(!succeeded(compile_headers(bad.c,bad.p,bad.f,op,bad.d,m))&&m.get()==sentinel,"atomic failure");require(bad.d.records().size()==1&&bad.d.records()[0].id.value()==2025&&bad.d.records()[0].detail=="Reference binding names neither a member nor a visible Header static object","inherited diagnostic");// Same parser, same semantic destination: only one replay per specialization.
    put(dir/"A.h","template<class T,int N> struct Box { T a[N]; int n=N; }; template<class T> using Ptr=T*;\n");
    put(dir/"B.h","struct Data { Box<int,4> a; Box<int,2+2> b; Box<float,4> c; Ptr<int> p; Ptr<int> q; };\n");
    frontend t(manifest);std::unique_ptr<header_compilation> tm;require(succeeded(compile_headers(t.c,t.p,t.f,op,t.d,tm))&&tm,"template compilation");
    require(tm->templates.size()==2&&tm->specializations.empty(),"template registry");
    require(tm->template_requests==5&&tm->template_replays==3&&tm->template_hits==2,"template replay reuse");
    auto data_id=tm->identities.find(tm->identities.root(),tm->strings.find("Data"),identity_kind::type);auto data_fields=tm->types.members(data_id);
    require(data_fields.size()==5&&data_fields[0].type==data_fields[1].type&&data_fields[0].type!=data_fields[2].type&&data_fields[3].type==data_fields[4].type,"canonical specialization identity");
    auto box_id=tm->identities.find(tm->identities.root(),tm->strings.find("Box<int,4>"),identity_kind::type);require(bool(box_id)&&tm->types.construction(box_id,1).bits()==4,"integer parameter construction");
    put(dir/"A.h","struct Leaf { int x=1; int y; }; struct Base { int inherited=2; };\n");
    put(dir/"B.h","struct Data : Base { Data():ref(value),value(3) { value=7; leaf.x=9; leaf.x=10; inherited=11; arr[1]=5; } Leaf leaf{2,3}; int arr[3]{1,2,3}; int& ref; int value=1; }; struct Many { Data entries[100000]; };\n");
    frontend ctor(manifest);std::unique_ptr<header_compilation> cm;require(succeeded(compile_headers(ctor.c,ctor.p,ctor.f,op,ctor.d,cm))&&cm,"constructor compile");
    const auto data_ctor=cm->identities.find(cm->identities.root(),cm->strings.find("Data"),identity_kind::type);
    require(cm->types.construction(data_ctor,3).bits()==7&&cm->types.construction(data_ctor,2).operand==4,"constructor forward override and reference");
    const auto program=cm->path_program(data_ctor);require(program.size()==6&&cm->objects.path_count()==6&&cm->objects.object_count()==0,"one type program, no objects");
    std::unordered_map<std::string,std::uint64_t> values;for(const auto& instruction:program)values.emplace(constructor_path(*cm,data_ctor,instruction.path),instruction.value.bits());
    require(values.at("leaf.x")==10&&values.at("leaf.y")==3&&values.at("arr[1]")==5&&values.at("inherited")==11,"nested last-write-wins and inherited path");
    std::cout<<"HEADER_CONSTRUCTION_CONTRACT_PASS paths=6 objects=0\n";
    std::cout<<"HEADER_COMPILER_DECLARATIONS_CONTRACT_PASS\nHEADER_COMPILER_TEMPLATES_CONTRACT_PASS requests=5 replays=3 hits=2\n";}
}
int main(int argc,char** argv){try{if(argc==1)contract();else if(argc==2)compile(path(argv[1]));else if(argc==3&&std::string_view(argv[1])=="--prepare-only")prepare_only(path(argv[2]));else throw std::runtime_error("args: [project.json] or --prepare-only project.json");return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
