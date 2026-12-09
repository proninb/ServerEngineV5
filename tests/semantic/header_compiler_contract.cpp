#include "project/semantic/header_compiler.hpp"
#include "filesystem_path.hpp"
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iomanip>
#include <initializer_list>
#include <map>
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
        if(t->index_member){const auto fields=m.types.members(id);const auto& f=fields[t->index_member-1];const auto bits=std::uint32_t(f.origin[0])|(std::uint32_t(f.origin[1])<<8)|(std::uint32_t(f.origin[2])<<16);const auto origin=(bits&0x800000u)?static_cast<std::int64_t>(bits)-0x1000000:bits;r.add("J ",n," ",origin);}
        std::size_t i=0;for(const auto& b:m.types.bases(id))r.add("B ",n," ",i++," ",who_name(m,b.who)," ",static_cast<unsigned>(b.access)," ",unsigned(b.flags));i=0;for(const auto& field:m.types.members(id)){const auto v=m.types.construction(id,static_cast<std::uint32_t>(i));r.add("M ",n," ",i++," ",m.strings.get(field.name)," ",shape(m,field.type)," ",static_cast<unsigned>(field.access)," ",static_cast<unsigned>(v.kind)," ",v.bits()," ",operand(m,v));}
    }else if(id.kind()==identity_kind::object){const auto object=m.objects.find_object(id);const auto* t=m.objects.object(object);if(!t)continue;const auto v=m.objects.construction(object);r.add("O ",who_name(m,id)," ",shape(m,t->type)," ",t->state&0xc0000000u," ",static_cast<unsigned>(v.kind)," ",v.bits()," ",operand(m,v));}}
    for(const auto& [raw,program]:m.path_programs){const auto id=identity_ref::from_raw(raw);for(const auto& instruction:program){
        const auto* descriptor=m.objects.path(instruction.path);semantic_type_ref resolved_leaf;
        require(descriptor&&descriptor->root==m.types.named(id)&&m.objects.resolve_path(descriptor->root,m.objects.steps(instruction.path),resolved_leaf)&&descriptor->value==resolved_leaf,"independently resolved construction path");
        const auto prefix=constructor_path(m,id,instruction.path);
        if(instruction.value.kind==semantic_value_kind::byte_array){
            const auto bytes=m.copy_bytes(instruction);require(bytes.size()==instruction.value.operand&&bytes.size()!=0,"bulk range");const auto* p=m.objects.path(instruction.path);semantic_type_ref leaf;require(p&&p->root==m.types.named(id)&&m.objects.resolve_path(p->root,m.objects.steps(instruction.path),leaf)&&p->value==leaf,"independently resolved bulk path");const auto* array=m.types.derived(leaf);require(array&&array->kind==semantic_derived_kind::bounded_array&&array->child==m.types.intrinsic(semantic_intrinsic::char_type)&&bytes.size()<=array->extent,"bulk array leaf");
            for(std::size_t i=0;i<bytes.size();++i){const auto byte=bytes[i];const auto signed_byte=byte>=128;const auto bits=signed_byte?static_cast<std::uint64_t>(static_cast<std::int64_t>(byte)-256):byte;r.add("C ",who_name(m,id)," ",prefix,"[",i,"] ",static_cast<unsigned>(signed_byte?semantic_value_kind::signed_integer:semantic_value_kind::unsigned_integer)," ",bits," 0");}
        }else r.add("C ",who_name(m,id)," ",prefix," ",static_cast<unsigned>(instruction.value.kind)," ",instruction.value.bits()," ",operand(m,instruction.value));
    }}
    for(const auto& item:m.objects.initializations()){require(item.target.member.is_path(),"expected byte path");const auto steps=m.objects.steps(item.target.member.payload());require(steps.size()==1&&steps[0].kind==semantic_step_kind::array_index,"expected byte index");r.add("I ",who_name(m,item.target.object)," ",steps[0].value," ",static_cast<unsigned>(item.value.kind)," ",item.value.bits()," ",operand(m,item.value));}
    for(const auto& w:m.warnings)r.add("W ",w.location.file.value()," ",w.location.range.offset," ",w.location.range.length," Repeated identical using alias declaration");r.write();}
// Test/benchmark only: compare the actual rule semantics, not local path IDs.
std::vector<semantic_step> endpoint_steps(const header_compilation& m,semantic_endpoint_ref e){require(bool(e),"invalid endpoint");if(e.is_pair())return {e.pair_step(0),e.pair_step(1)};return e.is_path()?m.objects.steps(e.payload()):std::vector<semantic_step>{{e.payload(),semantic_step_kind::member,{}}};}
void audit_bindings(const header_compilation& m){
    std::vector<std::pair<std::string,identity_ref>> owners;for(const auto& item:m.binding_programs){const auto id=identity_ref::from_raw(item.first);owners.emplace_back(who_name(m,id),id);}std::sort(owners.begin(),owners.end(),[](const auto& a,const auto& b){return a.first<b.first;});
    auto path_text=[&](semantic_type_ref root,semantic_endpoint_ref endpoint){semantic_type_ref leaf;auto steps=endpoint_steps(m,endpoint);require(m.objects.resolve_path(root,steps,leaf),"independent binding path check");if(endpoint.is_path()){const auto* p=m.objects.path(endpoint.payload());require(p&&p->root==root&&p->value==leaf,"stored binding path check");}std::ostringstream out;out<<shape(m,root)<<' '<<shape(m,leaf);for(const auto& step:steps)out<<' '<<static_cast<unsigned>(step.kind)<<':'<<step.value;return out.str();};
    for(const auto& [name,who]:owners){const auto rules=m.binding_program(who);const auto locations=m.binding_provenance(who);require(locations.size()==rules.size(),"binding provenance size");for(std::size_t i=0;i<rules.size();++i){const auto& rule=rules[i];const auto location=locations[i];const auto root=m.types.named(who);auto source_root=root;if(rule.static_referent){auto* obj=m.objects.object(m.objects.find_object(rule.static_referent));require(obj!=nullptr,"static binding object");source_root=obj->type;}std::cout<<"Q "<<name<<' '<<i<<' '<<unsigned(rule.address)<<' '<<(rule.static_referent?who_name(m,rule.static_referent):"-")<<' '<<path_text(root,rule.target_path)<<" -> "<<path_text(source_root,rule.referent_path)<<" @ "<<location.file.value()<<':'<<location.range.offset<<':'<<location.range.length<<'\n';}}
}

void require_stage(server_status status, const diagnostic_collection& d, const char* stage){
    if(succeeded(status))return;
    std::cerr<<stage<<" status="<<static_cast<unsigned>(status)<<'\n';
    for(const auto& entry:d.records())std::cerr<<"DIAGNOSTIC "<<entry.id.value()<<" "<<entry.detail<<" file="<<entry.location.file<<" line="<<entry.location.line<<" column="<<entry.location.column<<" offset="<<entry.location.offset<<'\n';
    throw std::runtime_error(stage);
}
struct frontend {project_configuration c;frontend_physical p;frontend_contextual f;diagnostic_collection d;explicit frontend(const fs::path& manifest,unsigned workers=1){require_stage(compose_project_configuration(manifest,op,d,c),d,"compose");require_stage(prepare_frontend_physical(c,op,d,p,workers),d,"physical");require_stage(prepare_frontend_contextual(c,p,op,d,f),d,"contextual");}};
void header_input(const fs::path& manifest){project_configuration config;diagnostic_collection diagnostics;require_stage(compose_project_configuration(manifest,op,diagnostics,config),diagnostics,"compose");const auto& pp=config.preprocessor();auto path_line=[](const fs::path& p){std::string utf8;require(filesystem_path_to_utf8(p,utf8)==filesystem_path_result::success,"UTF8 export");std::cout<<std::quoted(utf8)<<'\n';};std::cout<<"V5_HEADER_INPUT_01\n";path_line(pp.root_directory);std::cout<<pp.predefines.size()<<'\n';for(const auto& x:pp.predefines)std::cout<<std::quoted(x.name)<<' '<<std::quoted(x.replacement)<<'\n';std::cout<<pp.include_directories.size()<<'\n';for(const auto& x:pp.include_directories)std::cout<<std::quoted(x)<<'\n';std::cout<<config.headers().size()<<'\n';for(auto id:config.headers()){auto* f=config.find(id);require(f!=nullptr,"Header root");path_line(f->path);}}
void prepare_only(const fs::path& manifest){frontend f(manifest);require(f.d.empty(),"unexpected frontend diagnostic");std::cout<<"HEADER_FIXTURE_FRONTEND_PASS\n";}

void compile(const fs::path& manifest,bool audit=false,semantic_program_mode mode=semantic_program_mode::direct){frontend f(manifest);std::unique_ptr<header_compilation> out;auto st=compile_headers(f.c,f.p,f.f,op,f.d,out,nullptr,mode);if(!succeeded(st)){require(!out,"failed model was published");for(const auto& d:f.d.records())std::cout<<"E "<<d.id.value()<<" "<<d.detail<<'\n';if(f.d.empty())throw std::runtime_error("missing diagnostic");return;}require(out&&f.d.empty(),"success without model or unexpected diagnostics");for(auto id:f.c.headers())std::cout<<"F "<<id.value()<<'\n';project(*out);if(audit)audit_bindings(*out);}
void real_project(const fs::path& manifest,semantic_program_mode mode=semantic_program_mode::direct,bool profile=false){using clock=std::chrono::steady_clock;const auto start=clock::now();frontend f(manifest,8);const auto prepared=clock::now();std::unique_ptr<header_compilation> m;std::string conflict_report;header_execution_profile metrics;const auto status=compile_headers(f.c,f.p,f.f,op,f.d,m,&conflict_report,mode,profile?&metrics:nullptr);if(!conflict_report.empty())std::cerr<<conflict_report;require_stage(status,f.d,"Header compilation");require(bool(m),"Header model");const auto finished=clock::now();std::size_t rules=0,typed=0,rule_bytes=0,provenance_bytes=0;for(const auto& entry:m->binding_programs){rule_bytes+=entry.second.capacity()*sizeof(header_binding_rule);for(const auto& rule:entry.second){++rules;if(rule.target_path&&rule.referent_path)++typed;}}for(const auto& entry:m->binding_locations)provenance_bytes+=entry.second.capacity()*sizeof(header_location);require(rules==typed&&rules==m->binding_direct+m->binding_deferred,"incomplete binding program");
    std::size_t construction_records=0,logical_construction=0,live_bulk_runs=0,live_bulk_bytes=0;for(const auto& entry:m->path_programs)for(const auto& instruction:entry.second){++construction_records;if(instruction.value.kind==semantic_value_kind::byte_array){++live_bulk_runs;live_bulk_bytes+=instruction.value.operand;logical_construction+=instruction.value.operand;}else ++logical_construction;}
    std::cout<<"HEADER_REAL_PROJECT_PASS headers="<<f.c.headers().size()<<" types="<<m->types.size()<<" members="<<m->types.member_count()<<" templates="<<m->templates.size()<<" objects="<<m->objects.object_count()<<" binding_rules="<<rules<<" prepared_pairs="<<typed<<" frontend_ms="<<std::chrono::duration<double,std::milli>(prepared-start).count()<<" header_ms="<<std::chrono::duration<double,std::milli>(finished-prepared).count()<<" reuse_hits="<<m->header_reuse_hits<<" reuse_captures="<<m->header_reuse_captures<<" skipped_runs="<<m->header_reuse_runs_skipped<<" direct="<<m->binding_direct<<" prepared_targets="<<m->binding_prepared_targets<<" pending="<<m->binding_deferred<<" resolved_paths="<<m->binding_resolved_paths<<" selector_peak="<<m->binding_selector_peak<<" canonical_paths="<<m->objects.canonical_path_count()<<" packed_words="<<m->objects.packed_word_count()<<" inline_endpoints="<<m->objects.inline_count()<<" sharing_hits="<<m->objects.sharing_hits()<<" inline_pairs="<<m->objects.inline_pair_count()<<" aggregate_prepared="<<m->aggregate_prepared_values<<" string_batches="<<m->string_batches<<" string_byte_values="<<m->string_byte_values<<" program_requests="<<m->objects.program_requests()<<" path_records="<<m->objects.path_count()<<" path_object_storage_bytes="<<m->objects.storage_bytes()<<" binding_capacity_bytes="<<rule_bytes<<" provenance_capacity_bytes="<<provenance_bytes<<" construction_records="<<construction_records<<" logical_construction="<<logical_construction<<" construction_capacity_bytes="<<m->construction_capacity_bytes()<<" bulk_runs="<<live_bulk_runs<<" bulk_values="<<live_bulk_bytes<<" bulk_byte_capacity="<<m->construction_bytes.capacity()<<" bulk_fallback_records="<<m->bulk_fallback_records<<" bulk_expanded_prior="<<m->bulk_expanded_prior<<" construction_shape_requests="<<m->construction_shape_requests<<" construction_shape_hits="<<m->construction_shape_hits<<" construction_shape_ops="<<m->construction_shape_ops<<" construction_shared_words="<<m->construction_shared_words; if(profile){std::cout<<" type_commit_ns="<<metrics.type_commit_ns<<" override_commit_ns="<<metrics.override_commit_ns<<" binding_commit_ns="<<metrics.binding_commit_ns<<" pending_ns="<<metrics.pending_ns;
        const auto sample=[](const char* name,const header_sample_counter& value){std::cout<<' '<<name<<"_calls="<<value.calls<<' '<<name<<"_samples="<<value.samples<<' '<<name<<"_sample_ns="<<value.ns;};
        sample("cursor",metrics.input.cursor);sample("identifier",metrics.input.identifier);sample("parse_type",metrics.parse_type);sample("visible",metrics.visible);sample("constructor",metrics.constructor);sample("record",metrics.record);
        std::cout<<" identifier_hits="<<metrics.input.identifier_hits<<" identifier_misses="<<metrics.input.identifier_misses<<" visible_index_probes="<<metrics.visible_index_probes<<" visible_probes="<<metrics.visible_probes<<" replay_tokens="<<metrics.replay_tokens<<" member_names="<<metrics.member_names<<" record_index_grows="<<metrics.record_index_grows<<" record_scratch_frames="<<metrics.record_scratch_frames<<" record_scratch_reuses="<<metrics.record_scratch_reuses<<" record_scratch_bytes="<<metrics.record_scratch_bytes;
    } std::cout<<'\n';}

// Test-only census. Exact equality of shape keys, not a proof that programs
// are interchangeable: names, constants, owner identity and provenance differ.
void structural_census(const fs::path& manifest){
    frontend f(manifest,8);std::unique_ptr<header_compilation> m;
    require_stage(compile_headers(f.c,f.p,f.f,op,f.d,m),f.d,"census Header compilation");
    using key=std::vector<std::uint64_t>;
    struct group {std::uint64_t owners=0,operations=0;};
    using groups=std::map<key,group>;
    groups layouts,construction,bindings;
    const auto add=[](groups& g,key k,std::uint64_t ops){auto& x=g[std::move(k)];++x.owners;x.operations+=ops;};
    const auto path_key=[&](key& k,semantic_type_ref root,std::span<const semantic_step> steps){semantic_type_ref leaf;require(m->objects.resolve_path(root,steps,leaf),"census path resolution");k.push_back(leaf.value());k.push_back(steps.size());for(const auto& step:steps){k.push_back(static_cast<unsigned>(step.kind));k.push_back(step.value);}};
    for(std::uint32_t slot=1;slot<=m->identities.size();++slot){
        const auto id=m->identities.at_slot(slot);if(id.kind()!=identity_kind::type)continue;
        const auto* t=m->types.find(id);if(!t||!t->defined||t->kind!=semantic_named_kind::record)continue;
        const auto root=m->types.named(id);const auto bases=m->types.bases(id);const auto members=m->types.members(id);
        key layout{static_cast<unsigned>(t->record_kind),t->polymorphic,t->index_member,bases.size(),members.size()};
        for(const auto& b:bases)layout.insert(layout.end(),{b.who.value(),static_cast<unsigned>(b.access),b.flags});
        for(const auto& member:members)layout.insert(layout.end(),{member.type.value(),static_cast<unsigned>(member.access),member.origin[0],member.origin[1],member.origin[2]});
        add(layouts,std::move(layout),members.size());
        const auto program=m->path_program(id);
        if(!program.empty()){key k;for(const auto& instruction:program){k.push_back(static_cast<unsigned>(instruction.value.kind));k.push_back(instruction.value.kind==semantic_value_kind::byte_array?instruction.value.operand:0u);const auto steps=m->objects.steps(instruction.path);path_key(k,root,steps);}add(construction,std::move(k),program.size());}
        const auto rules=m->binding_program(id);
        if(!rules.empty()){key k;for(const auto& rule:rules){k.push_back(rule.address);k.push_back(bool(rule.static_referent));auto source_root=root;if(rule.static_referent){const auto* obj=m->objects.object(m->objects.find_object(rule.static_referent));require(obj!=nullptr,"census static WHO");source_root=obj->type;}const auto target=endpoint_steps(*m,rule.target_path),source=endpoint_steps(*m,rule.referent_path);path_key(k,root,target);path_key(k,source_root,source);}add(bindings,std::move(k),rules.size());}
    }
    const auto emit=[](const char* name,const groups& g){std::uint64_t owners=0,ops=0,repeated=0,repeated_ops=0,max_group=0,repeated_groups=0;for(const auto& entry:g){const auto& x=entry.second;owners+=x.owners;ops+=x.operations;max_group=(std::max)(max_group,x.owners);if(x.owners>1){++repeated_groups;repeated+=x.owners;repeated_ops+=x.operations;}}std::cout<<'"'<<name<<"\":{\"owners\":"<<owners<<",\"groups\":"<<g.size()<<",\"operations\":"<<ops<<",\"repeated_groups\":"<<repeated_groups<<",\"owners_in_repeated_groups\":"<<repeated<<",\"operations_in_repeated_groups\":"<<repeated_ops<<",\"largest_group\":"<<max_group<<'}';};
    std::cout<<'{';emit("record_layout",layouts);std::cout<<',';emit("path_program",construction);std::cout<<',';emit("binding_program",bindings);std::cout<<"}\n";
}
// External sampling only; no timers or probes inside parser hot loops.
void cpu_loop(const fs::path& manifest){frontend f(manifest,8);std::cout<<"CPU_HEADER_LOOP_BEGIN rounds=8\n"<<std::flush;for(unsigned i=0;i<8;++i){std::unique_ptr<header_compilation> m;require_stage(compile_headers(f.c,f.p,f.f,op,f.d,m),f.d,"CPU Header compilation");require(bool(m),"CPU candidate");}std::cout<<"CPU_HEADER_LOOP_END rounds=8\n";}

// Diagnostic driver only. No timing calls or changes inside the compiler.
void cpu_phases(const fs::path& manifest){
    using clock=std::chrono::steady_clock;
    const auto utc=[](){return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::system_clock::now().time_since_epoch()).count();};
    frontend f(manifest,8);
    for(unsigned i=0;i<8;++i){
        std::unique_ptr<header_compilation> m;
        const auto compile_utc=utc();const auto begin=clock::now();
        const auto status=compile_headers(f.c,f.p,f.f,op,f.d,m);
        const auto compiled=clock::now();const auto compile_end_utc=utc();
        require_stage(status,f.d,"CPU Header compilation");require(bool(m),"CPU candidate");
        const auto destroy_utc=utc();const auto destroy_begin=clock::now();
        m.reset();
        const auto destroyed=clock::now();const auto destroy_end_utc=utc();
        std::cout<<"CPU_HEADER_PHASE round="<<i<<" compile_ms="<<std::chrono::duration<double,std::milli>(compiled-begin).count()
                 <<" destroy_ms="<<std::chrono::duration<double,std::milli>(destroyed-destroy_begin).count()
                 <<" compile_begin_utc_ns="<<compile_utc<<" compile_end_utc_ns="<<compile_end_utc
                 <<" destroy_begin_utc_ns="<<destroy_utc<<" destroy_end_utc_ns="<<destroy_end_utc<<'\n'<<std::flush;
    }
    std::cout<<"CPU_HEADER_PHASES_PASS rounds=8\n";
}

void reuse_contract(const fs::path& dir,const fs::path& manifest){
    const auto common=dir/"Common.h",outer=dir/"Outer.h";
    const std::string shared="#pragma once\nstatic bool U_AlwaysActive=true; struct U_BLOCK { bool& Activation=U_AlwaysActive; bool& ParentActivation=U_AlwaysActive; };\n";
    const auto compile_model=[&](){frontend f(manifest);std::unique_ptr<header_compilation> m;std::string report;const auto status=compile_headers(f.c,f.p,f.f,op,f.d,m,&report);if(!report.empty())std::cerr<<report;require_stage(status,f.d,"reuse compiler");return m;};
    const auto reject_model=[&](){frontend f(manifest);std::unique_ptr<header_compilation> m;require(!succeeded(compile_headers(f.c,f.p,f.f,op,f.d,m))&&!m,"non-reusable conflicting static WHO must fail");require(!f.d.empty(),"conflict diagnostic");};
    put(common,shared);put(outer,"#pragma once\n#include \"Common.h\"\nstruct Outer { U_BLOCK b; };\n");
    put(dir/"A.h","#include \"Outer.h\"\nstruct A { U_BLOCK b; };\n");
    put(dir/"B.h","#include \"Common.h\"\n#include \"Outer.h\"\nstruct B { Outer b; };\n");
    auto m=compile_model();require(m->header_reuse_hits==2&&m->header_reuse_captures==2&&m->header_reuse_runs_skipped>=2,"nested once replay counters");require(m->objects.object_count()==1,"shared static object WHO");
    auto id=m->identities.find(m->identities.root(),m->strings.find("U_BLOCK"),identity_kind::type);require(bool(id),"U_BLOCK WHO");const auto a=m->types.construction(id,0),b=m->types.construction(id,1);require(a.kind==semantic_value_kind::object_binding&&a==b,"both references preserve original WHO");
    std::size_t definitions=0,first=0,second=0;for(const auto& c:m->contributions)if(c.who==id&&c.kind==header_contribution_kind::definition){++definitions;if(!first)first=c.root.value();else second=c.root.value();}require(definitions==2&&first&&second&&first!=second,"replay definition provenance across roots");
    // Parent was first captured with child already once-suppressed; current
    // parent enters that child. Replay the child tape at the include event.
    put(dir/"A.h","#include \"Common.h\"\n#include \"Outer.h\"\nstruct A { U_BLOCK b; };\n");
    put(dir/"B.h","#include \"Outer.h\"\nstruct B { Outer b; };\n");
    m=compile_model();require(m->header_reuse_hits==1&&m->objects.object_count()==1,"once state differs in opposite direction");
    // Active macro writes, even a net-zero macro state, forbid reuse.
    put(common,"#pragma once\n#define TEMP\n#undef TEMP\nstatic bool U_AlwaysActive=true; struct U_BLOCK { bool& Activation=U_AlwaysActive; };\n");
    put(dir/"A.h","#include \"Common.h\"\nstruct A { U_BLOCK b; };\n");put(dir/"B.h","#include \"Common.h\"\nstruct B { U_BLOCK b; };\n");reject_model();
    // A physically identical non-once file is not a cache entry.
    put(common,"static bool U_AlwaysActive=true; struct U_BLOCK { bool& Activation=U_AlwaysActive; };\n");reject_model();
    // Different incoming macro tables may not reuse the same file.
    put(common,shared);put(dir/"B.h","#define FLAG\n#include \"Common.h\"\nstruct B { U_BLOCK b; };\n");reject_model();
    // Inactive macro writes have no semantic effect; once remains per root.
    put(common,"#pragma once\n#ifdef NEVER\n#define TEMP\n#endif\nstatic bool U_AlwaysActive=true; struct U_BLOCK { bool& Activation=U_AlwaysActive; };\n");
    put(dir/"A.h","#include \"Common.h\"\n#include \"Common.h\"\nstruct A { U_BLOCK b; };\n");put(dir/"B.h","#include \"Common.h\"\nstruct B { U_BLOCK b; };\n");m=compile_model();require(m->header_reuse_hits==1&&m->objects.object_count()==1,"inactive macro and per-root once");
    // Namespace and mid-record includes cannot be global semantic tape hits.
    put(common,"#pragma once\nstruct Inner { int v; };\n");put(dir/"A.h","namespace A {\n#include \"Common.h\"\n}\n");put(dir/"B.h","namespace B {\n#include \"Common.h\"\n}\n");m=compile_model();require(m->header_reuse_hits==0,"namespace invalidates capture");
    put(common,"#pragma once\nint v;\n");put(dir/"A.h","struct A {\n#include \"Common.h\"\n};\n");put(dir/"B.h","struct B {\n#include \"Common.h\"\n};\n");m=compile_model();require(m->header_reuse_hits==0,"record fragment not reusable");
    for(auto name:{"A","B"}){const auto who=m->identities.find(m->identities.root(),m->strings.find(name),identity_kind::type);require(m->types.members(who).size()==1,"both fragment members retained");}
    // Separate physical files with identical names do not share WHO.
    put(dir/"A.h","#pragma once\nstatic int value=1; struct A { int& ref=value; };\n");put(dir/"B.h","#pragma once\nstatic int value=1; struct B { int& ref=value; };\n");m=compile_model();require(m->objects.object_count()==2&&m->header_reuse_hits==0,"no static WHO coalescing");
    std::cout<<"HEADER_SEMANTIC_REUSE_CONTRACT_PASS scenarios=9\n";
}

void direct_contract(const fs::path& dir,const fs::path& manifest){
    put(dir/"A.h",R"(struct Later; struct Base { int value; }; struct Derived : Base { int other; }; struct Part { Base& ref; int& number; }; static int shared=3;
struct Holder { Later& next; int& forward=next.value; Derived d; Part p{d,shared}; int v; int* ptr; Holder(){ptr=&v;} };)");
    put(dir/"B.h","struct Later { int value; };\n");
    frontend f(manifest);std::unique_ptr<header_compilation> g;require_stage(compile_headers(f.c,f.p,f.f,op,f.d,g),f.d,"direct rules");
    require(g&&g->binding_direct==3&&g->binding_prepared_targets==3&&g->binding_deferred==1&&g->binding_resolved_paths==8,"exact direct and pending counts");
    const auto id=g->identities.find(g->identities.root(),g->strings.find("Holder"),identity_kind::type);const auto program=g->binding_program(id);require(program.size()==4&&g->binding_provenance(id).size()==4,"rule/provenance order");
    const auto forward=endpoint_steps(*g,program[0].referent_path);require(forward.size()==3&&forward[1].kind==semantic_step_kind::dereference,"forward path dereference");
    const auto base=endpoint_steps(*g,program[1].referent_path);require(base.size()==2&&base.back().kind==semantic_step_kind::base,"base conversion");
    require(program[2].static_referent&&endpoint_steps(*g,program[2].referent_path).empty(),"static WHO fallback");require(program[3].address,"address rule");
    const auto root=g->types.named(id);require(!program[3].target_path.is_path()&&!program[3].referent_path.is_path(),"direct members inline");
    for(const auto& rule:program){semantic_type_ref leaf;require(g->objects.resolve_path(root,endpoint_steps(*g,rule.target_path),leaf),"target check");auto referent_root=root;if(rule.static_referent)referent_root=g->objects.object(g->objects.find_object(rule.static_referent))->type;require(g->objects.resolve_path(referent_root,endpoint_steps(*g,rule.referent_path),leaf),"referent check");}
    require(g->objects.canonical_path_count()==0,"type-owned paths must not enter global canonical index");
    const auto scratch=endpoint_steps(*g,program[3].target_path);semantic_type_ref leaf;require(g->objects.resolve_path(root,scratch,leaf),"canonical target type");std::uint32_t first=0,same=0;
    require(succeeded(g->objects.intern_resolved_path(root,scratch,leaf,first))&&succeeded(g->objects.intern_resolved_path(root,scratch,leaf,same))&&same==first,"canonical trusted hit");
    require(!succeeded(g->objects.intern_resolved_path(root,scratch,g->types.intrinsic(semantic_intrinsic::float_type),same)),"conflicting canonical leaf rejected");
    // Full-width indices survive compact storage without truncation.
    auto integer=g->types.intrinsic(semantic_intrinsic::signed_int);semantic_type_ref big;require(succeeded(g->types.derive(integer,semantic_derived_kind::bounded_array,0x100000002ull,big)),"wide array");
    const semantic_step wide{0x100000001ull,semantic_step_kind::array_index,{}};std::uint32_t wide_id=0;require(succeeded(g->objects.append_program_path(big,std::span{&wide,1},integer,wide_id))&&g->objects.steps(wide_id)==std::vector<semantic_step>{wide},"wide index roundtrip");
    require(g->objects.resolve_path(big,g->objects.steps(wide_id),leaf)&&leaf==integer,"wide index validation");
    require(g->objects.canonical_path_count()==1,"only object canonical request indexed");
    std::unique_ptr<header_compilation> shared;require_stage(compile_headers(f.c,f.p,f.f,op,f.d,shared,nullptr,semantic_program_mode::selective),f.d,"selective rules");
    require(shared->binding_program(id).size()==4&&shared->objects.canonical_path_count()==0,"selective no global index");
    // Repeated identical program paths share only within the optional bounded cache.
    const auto steps=endpoint_steps(*shared,shared->binding_program(id)[0].referent_path);semantic_type_ref selected_leaf;require(shared->objects.resolve_path(root,steps,selected_leaf),"selective leaf");std::uint32_t a=0,b=0;require(succeeded(shared->objects.append_program_path(root,steps,selected_leaf,a))&&succeeded(shared->objects.append_program_path(root,steps,selected_leaf,b))&&a==b&&shared->objects.sharing_hits()>0,"selective exact reuse");
    require(program[1].referent_path.is_pair(),"two selectors inline");
    const semantic_step short_a{8191,semantic_step_kind::member,{}},short_b{8191,semantic_step_kind::array_index,{}};
    const auto pair=semantic_endpoint_ref::pair(short_a,short_b);require(pair.is_pair()&&pair.pair_step(0)==short_a&&pair.pair_step(1)==short_b,"inline pair boundary");
    auto too_wide=short_b;too_wide.value=8192;require(!semantic_endpoint_ref::pair(short_a,too_wide),"wide pair fallback");
    require(!g->objects.endpoint_type({program[2].static_referent,pair},leaf),"object canonical keys reject inline pairs");
    std::cout<<"HEADER_COMPACT_PATH_CONTRACT_PASS wide=1 inline=1 canonical_separate=1 selective=1\n";
    shared.reset();put(dir/"A.h","struct Bad { int& r=missing.x; };\n");put(dir/"B.h","struct Good { int a; };\n");frontend invalid(manifest);
    require(!succeeded(compile_headers(invalid.c,invalid.p,invalid.f,op,invalid.d,g))&&!g,"failed replacement must leave no current G");require(invalid.d.records().size()==1&&invalid.d.records()[0].detail=="Unknown referent in Header aggregate reference","exact binding diagnostic");
    put(dir/"A.h","struct Corrected { int value; };\n");put(dir/"B.h","");frontend corrected(manifest);
    require_stage(compile_headers(corrected.c,corrected.p,corrected.f,op,corrected.d,g),corrected.d,"corrected retry");
    require(g&&g->identities.find(g->identities.root(),g->strings.find("Corrected"),identity_kind::type),"retry publishes current WHO");
    require(!g->strings.find("Holder")&&!g->strings.find("Bad"),"no previous or failed WHO in retry");
    put(dir/"A.h","struct Bad { int& r=missing.x; };\n");
    put(dir/"B.h","struct LaterError { UNKNOWN a; };\n");frontend precedence(manifest);require(!succeeded(compile_headers(precedence.c,precedence.p,precedence.f,op,precedence.d,g))&&!g,"later declaration failure leaves no current G");require(precedence.d.records().size()==1&&precedence.d.records()[0].detail=="Header Parser V2 named type is unknown","V4 declaration-before-binding precedence");
    put(dir/"A.h","struct Final { int n; };\n");put(dir/"B.h","");frontend final_input(manifest);
    require_stage(compile_headers(final_input.c,final_input.p,final_input.f,op,final_input.d,g),final_input.d,"second corrected retry");
    require(g&&g->identities.find(g->identities.root(),g->strings.find("Final"),identity_kind::type),"second retry current WHO");
    require(!g->strings.find("Corrected")&&!g->strings.find("LaterError"),"only final input remains");
    std::cout<<"HEADER_DIRECT_SEMANTIC_CONTRACT_PASS direct=3 pending=1 paths=8 candidate_discarded=1\n";
    put(dir/"A.h","struct Replacement { float n; };\n");frontend replacement(manifest);
    require_stage(compile_headers(replacement.c,replacement.p,replacement.f,op,replacement.d,g),replacement.d,"successful replacement");
    require(g&&g->identities.find(g->identities.root(),g->strings.find("Replacement"),identity_kind::type)&&!g->strings.find("Final"),"successful replacement has no old WHO");
    std::cout<<"HEADER_SINGLE_CURRENT_CONTRACT_PASS failure=2 retry=2 replacement=1 old_who_absent=1\n";
    put(dir/"A.h",R"(struct Leaf { int x; char name[8]; }; struct Batch { Leaf leaf{.x=2}; char text[8]="abc"; int arr[2]{3,4}; Batch(){leaf.name="xyz"; leaf.name[1]=65; text[0]=66; arr[0]=8;} };)");put(dir/"B.h","");
    frontend batch(manifest);std::unique_ptr<header_compilation> bm;require_stage(compile_headers(batch.c,batch.p,batch.f,op,batch.d,bm),batch.d,"direct aggregate/string batch");
    require(bm->aggregate_prepared_values==3&&bm->string_batches==2&&bm->string_byte_values==8,"prepared leaves and byte batch counts");
    const auto batch_who=bm->identities.find(bm->identities.root(),bm->strings.find("Batch"),identity_kind::type);const auto values=bm->path_program(batch_who);require(values.size()==11,"last wins no duplicate paths");
    const auto value_at=[&](std::initializer_list<std::uint64_t> indices){for(const auto& value:values){auto steps=bm->objects.steps(value.path);if(steps.size()!=indices.size())continue;std::size_t index=0;bool match=true;for(auto v:indices)match&=steps[index++].value==v;if(match)return value.value.bits();}throw std::runtime_error("batch path missing");};
    require(value_at({0,1,1})==65&&value_at({1,0})==66&&value_at({2,0})==8&&value_at({0,1,3})==0,"byte and scalar override semantics");
    std::cout<<"HEADER_DIRECT_EXECUTION_CONTRACT_PASS aggregate=3 bytes=8 inline_pair=1\n";
    require(bm->bulk_fallback_records==1&&bm->bulk_runs==0,"overlap preserves legacy leaf last-wins");
    put(dir/"A.h",R"(struct S { char text[16]="A\xFF"; char other[8]=""; int x[2]{1,2}; };)");put(dir/"B.h","");
    frontend bulk(manifest);std::unique_ptr<header_compilation> gm;require_stage(compile_headers(bulk.c,bulk.p,bulk.f,op,bulk.d,gm),bulk.d,"bulk compiler");
    const auto sw=gm->identities.find(gm->identities.root(),gm->strings.find("S"),identity_kind::type);const auto instructions=gm->path_program(sw);require(instructions.size()==4&&gm->bulk_runs==2&&gm->bulk_values==4,"disjoint bulk runs");
    const auto first_bytes=gm->copy_bytes(instructions[0]),second=gm->copy_bytes(instructions[1]);require(first_bytes.size()==3&&first_bytes[0]==65&&first_bytes[1]==255&&first_bytes[2]==0&&second.size()==1&&second[0]==0,"exact bytes no implicit padding");
    put(dir/"B.h",R"(struct S { char text[16]="A\xFF"; char other[8]=""; int x[2]{1,2}; };)");frontend repeat(manifest);std::unique_ptr<header_compilation> rm;require_stage(compile_headers(repeat.c,repeat.p,repeat.f,op,repeat.d,rm),repeat.d,"bulk repeated definition");require(rm->bulk_expanded_prior==2&&rm->path_program(sw).size()==6,"repeated definition exact leaf comparison");
    put(dir/"B.h",R"(struct S { char text[16]="B\xFF"; char other[8]=""; int x[2]{1,2}; };)");frontend conflict_bulk(manifest);require(!succeeded(compile_headers(conflict_bulk.c,conflict_bulk.p,conflict_bulk.f,op,conflict_bulk.d,rm))&&!rm,"bulk conflict leaves no current G");require(conflict_bulk.d.records().size()==1&&conflict_bulk.d.records()[0].detail=="Nested constructor default conflicts with Graph","bulk conflict diagnostic");
    std::cout<<"HEADER_BULK_CONSTRUCTION_CONTRACT_PASS disjoint=1 overlap=1 repeated=1 conflict=1 signed_bytes=1\n";

}

void contract(){const auto dir=fs::current_path()/"header-compiler-contract";require(fs::create_directory(dir),"fixture exists");struct cleanup{fs::path p;~cleanup(){std::error_code ec;fs::remove_all(p,ec);}} guard{dir};
    const auto manifest=dir/"project.json";put(manifest,R"({"version":1,"name":"Root","project":[{"name":"A","type":"header","path":"A.h"},{"name":"B","type":"header","path":"B.h"},{"name":"S","type":"source","path":"S.page"}],"preprocessor":{"predefines":[]}})");
    put(dir/"A.h","namespace N { typedef unsigned short U; using Nominal = int; using Ptr = int*; enum class E : unsigned char { A=1, B }; static float initial=0.1f; struct Forward; struct Base { U x; }; }\n");
    put(dir/"B.h","namespace N { struct Forward { Forward* next; }; static float initial=0.1f; struct Data : Base { float& ref = local; float local=0.1f; float& ext=initial; Nominal i; Ptr p; E e=E::B; int values[2*3]; int (&array_ref)[6]; }; }\n");
    // This is deliberately not valid Source semantics; Header never consumes it.
    put(dir/"S.page","Unknown object;\n");
    frontend f(manifest);std::unique_ptr<header_compilation> m;require(succeeded(compile_headers(f.c,f.p,f.f,op,f.d,m)),"compile headers");require(m&&m->types.size()==6&&m->objects.object_count()==2,"type and static domain counts");auto name=[&](identity_ref scope,std::string_view s,identity_kind k){return m->identities.find(scope,m->strings.find(s),k);};const auto ns=name(m->identities.root(),"N",identity_kind::namespace_scope);const auto data=name(ns,"Data",identity_kind::type);require(bool(data),"Data WHO");const auto fields=m->types.members(data);require(fields.size()==8,"members");require(m->types.construction(data,0).kind==semantic_value_kind::member_binding&&m->types.construction(data,0).operand==2,"forward local binding");require(m->types.construction(data,1).bits()==0x3fb99999a0000000ULL,"Header float rounding");require(m->types.construction(data,2).kind==semantic_value_kind::object_binding,"static binding");require(m->types.construction(data,5).bits()==2,"enum default");const auto* array=m->types.derived(fields[6].type);require(array&&array->extent==6,"array expression");require(m->types.bases(data).size()==1,"base");require(bool(m->alias(name(ns,"Ptr",identity_kind::type))),"alias reuse");
    put(dir/"B.h","namespace N { struct Bad : Base { unsigned short& in=x; }; }\n");frontend bad(manifest);require(!succeeded(compile_headers(bad.c,bad.p,bad.f,op,bad.d,m))&&!m,"failed compilation leaves no current G");require(bad.d.records().size()==1&&bad.d.records()[0].id.value()==2025&&bad.d.records()[0].detail=="Reference binding names neither a member nor a visible Header static object","inherited diagnostic");// Same parser, same semantic destination: only one replay per specialization.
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
    put(dir/"A.h",R"(template<int L> struct [[cw::index(L, values)]] History { int values[3]; };
struct Base { virtual ~Base() {} virtual int run() const=0; int value; };
struct Part { int& in; char label[4]; };
static char backing[4]="ab";
)");
    put(dir/"B.h",R"(struct X:Base { History<-1> h; int& ref=h[-1]; Part part{h[0]}; int* p; char name[5]="A\x42"; const char* text="shared"; const char* again="shared"; int run() const override { return 0; } X& operator+=(int) & noexcept; bool operator!() const; X(){ p=&h[1]; part.label="xy"; } }; 
)");
    frontend extended(manifest);std::unique_ptr<header_compilation> em;require_stage(compile_headers(extended.c,extended.p,extended.f,op,extended.d,em),extended.d,"extended compiler");require(bool(em),"extended model");
    auto get=[&](std::string_view n){return em->identities.find(em->identities.root(),em->strings.find(n),identity_kind::type);};const auto x=get("X"),history=get("History<-1>");require(em->types.find(x)->polymorphic,"virtual ABI flag");require(em->types.find(history)->index_member==1&&em->types.members(history)[0].origin[0]==255&&em->types.members(history)[0].origin[2]==255,"index origin");
    const auto rules=em->binding_program(x);require(rules.size()==3,"relative rules");for(const auto& rule:rules)require(rule.target_path&&rule.referent_path,"local typed path pair");const auto refsteps=endpoint_steps(*em,rules[0].referent_path);require(refsteps.size()==3&&refsteps.back().kind==semantic_step_kind::array_index&&refsteps.back().value==0,"logical -1 to physical index 0");require(rules[2].address,"pointer address rule");
    put(dir/"B.h","struct Deferred { int& r=missing.x; };\n");frontend deferred(manifest);std::unique_ptr<header_compilation> rejected_model;
    require(!succeeded(compile_headers(deferred.c,deferred.p,deferred.f,op,deferred.d,rejected_model))&&!rejected_model,"invalid binding without instances");require(deferred.d.records().size()==1&&deferred.d.records()[0].detail=="Unknown referent in Header aggregate reference","binding diagnostic");
    put(dir/"A.h","struct Conflict { int field=1; };\n");put(dir/"B.h","struct Conflict { int field=2; };\n");frontend conflict(manifest);std::string report;
    require(!succeeded(compile_headers(conflict.c,conflict.p,conflict.f,op,conflict.d,rejected_model,&report))&&!rejected_model,"conflict rejection");require(report.find("type=/Conflict")!=std::string::npos&&report.find("member mismatch index=0 member=field")!=std::string::npos&&report.find("previous_default kind=2 bits=1")!=std::string::npos&&report.find("candidate_default kind=2 bits=2")!=std::string::npos,"conflict report");
    require(em->objects.object_count()==2,"literal backing deduplication");const auto first=em->types.construction(x,5),second=em->types.construction(x,6);require(first.kind==semantic_value_kind::object_binding&&first==second,"shared literal WHO");
    require(em->objects.initializations().size()==8,"literal and static backing bytes");
    require(em->path_program(x).size()==2&&em->bulk_runs==2&&em->bulk_values==6,"two bulk string instructions including NUL");
    std::cout<<"HEADER_EXTENDED_CONTRACT_PASS rules=3 typed=3 invalid_rejected=1 literal_objects=1 conflict_report=1\n";
    direct_contract(dir,manifest);
    reuse_contract(dir,manifest);
    // Real lexical/contextual frontend: multiple runs with substituted tokens,
    // a large member set, a forward name, and a qualified type lookup.
    put(dir/"A.h","namespace Ns { struct Field { int n; }; }\n#define FIELD Ns\n");
    // Macro scopes are root-local, so B owns its define; do not depend on A's PP state.
    std::string large="#define FIELD Ns\nstruct Wide { int& first=last; FIELD::Field f;\n";
    for(unsigned i=0;i<160;++i)large+="int f"+std::to_string(i)+"="+std::to_string(i)+";\n";
    large+="int last=91; Wide(){f159=17;} };\n";
    put(dir/"B.h",large);
    frontend wide(manifest);std::unique_ptr<header_compilation> wm;header_execution_profile wp;
    require_stage(compile_headers(wide.c,wide.p,wide.f,op,wide.d,wm,nullptr,semantic_program_mode::direct,&wp),wide.d,"parser execution");
    const auto wide_id=wm->identities.find(wm->identities.root(),wm->strings.find("Wide"),identity_kind::type);
    require(wm->types.members(wide_id).size()==163,"record index growth count");
    require(wm->types.construction(wide_id,0).operand==163&&wm->types.construction(wide_id,161).bits()==17,"record index lookup and forward binding");
    require(wp.record_index_grows>=4&&wp.input.cursor.calls>500&&wp.input.identifier.calls>100&&wp.visible.calls>0,"parser profile counters");
    std::cout<<"HEADER_PARSER_EXECUTION_CONTRACT_PASS members=163 forward=1 macro=1\n";
    // Parent frame stays active through template replay. Subsequent records
    // reuse exactly the same names and buffers with different ordinals/values.
    put(dir/"A.h",R"(template<class T> struct ScratchChild { T value; char inner[8]="inner"; };
struct ScratchA { char text[16]="first"; int& first=last; ScratchChild<int> child; int last=7; int matrix[1][1][1][1][2]; };
struct ScratchB { int last=9; int& first=last; char text[16]="second"; ScratchChild<float> child; };
struct ScratchC { int last=13; char text[16]="third"; int& first=last; };)");put(dir/"B.h","");
    frontend reuse_scratch(manifest);std::unique_ptr<header_compilation> sm;header_execution_profile sp;
    require_stage(compile_headers(reuse_scratch.c,reuse_scratch.p,reuse_scratch.f,op,reuse_scratch.d,sm,nullptr,semantic_program_mode::direct,&sp),reuse_scratch.d,"structural scratch");
    const auto find_scratch=[&](const char* n){return sm->identities.find(sm->identities.root(),sm->strings.find(n),identity_kind::type);};
    const auto sa=find_scratch("ScratchA"),sb=find_scratch("ScratchB"),sc=find_scratch("ScratchC");
    require(sm->types.members(sa).size()==5&&sm->types.members(sb).size()==4&&sm->types.members(sc).size()==3,"isolated reusable member frames");
    require(sm->types.construction(sa,1).operand==4&&sm->types.construction(sb,1).operand==1&&sm->types.construction(sc,2).operand==1,"reused name index and forward reference");
    auto matrix=sm->types.members(sa)[4].type;for(unsigned i=0;i<5;++i){const auto* a=sm->types.derived(matrix);require(a&&a->kind==semantic_derived_kind::bounded_array&&a->extent==(i==4?2u:1u),"wide rank overflow");matrix=a->child;}
    require(matrix==sm->types.intrinsic(semantic_intrinsic::signed_int),"wide rank leaf");
    for(const auto& e:std::array{std::pair{sa,std::string_view{"first"}},std::pair{sb,std::string_view{"second"}},std::pair{sc,std::string_view{"third"}}}){const auto p=sm->path_program(e.first);require(p.size()==1,"scratch bulk program");const auto b=sm->copy_bytes(p.front());require(b.size()==e.second.size()+1&&b.back()==0&&std::equal(e.second.begin(),e.second.end(),b.begin()),"scratch bytes copied, not borrowed by G");}
    require(sp.record_scratch_frames>=2&&sp.record_scratch_reuses>=2&&sp.record_scratch_bytes>0,"scratch nesting and reuse accounting");
    std::cout<<"HEADER_STRUCTURAL_EXECUTION_CONTRACT_PASS frames="<<sp.record_scratch_frames<<" reuses="<<sp.record_scratch_reuses<<" rank=5 bytes=1\n";

    // Exact whole-program shape sharing across distinct WHO, with different
    // values and field names. A same-size shape with a different middle path,
    // leaf type or byte count must never share the wrong selectors.
    put(dir/"A.h",R"(struct ShapeA { int x[8]{1,2,3,4,5,6,7,8}; char text[8]="abc"; };
struct ShapeB { int y[8]{8,7,6,5,4,3,2,1}; char label[8]="xyz"; };
struct ShapeC { float z[8]{1,2,3,4,5,6,7,8}; char label[8]="xyz"; };
struct ShapeD { int z[8]{1,2,3,4,5,6,7,8}; char label[8]="abcd"; };
struct ShapeE { int z[8]{8,7,6,5,4,3,2,1}; char label[8]="xyz"; ShapeE(){z[2]=42;} };
)");put(dir/"B.h","");frontend shape_frontend(manifest);std::unique_ptr<header_compilation> shape_model;
    require_stage(compile_headers(shape_frontend.c,shape_frontend.p,shape_frontend.f,op,shape_frontend.d,shape_model),shape_frontend.d,"construction shape");
    auto shape_id=[&](const char* name){return shape_model->identities.find(shape_model->identities.root(),shape_model->strings.find(name),identity_kind::type);};
    const auto shape_a=shape_id("ShapeA"),shape_b=shape_id("ShapeB"),shape_c=shape_id("ShapeC"),shape_d=shape_id("ShapeD"),shape_e=shape_id("ShapeE");
    const auto prog_a=shape_model->path_program(shape_a),prog_b=shape_model->path_program(shape_b),prog_c=shape_model->path_program(shape_c),prog_d=shape_model->path_program(shape_d),prog_e=shape_model->path_program(shape_e);
    require(prog_a.size()==9&&prog_b.size()==9&&prog_c.size()==9&&prog_d.size()==9&&prog_e.size()==9,"shape sizes");
    require(shape_model->construction_shape_hits==1&&shape_model->construction_shape_ops==9&&shape_model->construction_shared_words==17,"shape hit accounting");
    for(std::size_t i=0;i<prog_a.size();++i){const auto* pa=shape_model->objects.path(prog_a[i].path);const auto* pb=shape_model->objects.path(prog_b[i].path);require(pa&&pb&&pa->root==shape_model->types.named(shape_a)&&pb->root==shape_model->types.named(shape_b)&&prog_a[i].path!=prog_b[i].path&&pa->steps.begin==pb->steps.begin&&pa->steps.count==pb->steps.count&&pa->value==pb->value,"shared immutable range, distinct owner descriptors");}
    require(prog_a[0].value.bits()==1&&prog_b[0].value.bits()==8&&prog_e[2].value.bits()==42,"individual values and last wins");
    require(shape_model->copy_bytes(prog_a.back())[0]=='a'&&shape_model->copy_bytes(prog_b.back())[0]=='x'&&shape_model->copy_bytes(prog_d.back()).size()==5,"individual bytes and length miss");
    require(shape_model->objects.path(prog_a[0].path)->value!=shape_model->objects.path(prog_c[0].path)->value,"different leaf miss");
    // Repeated definition of a shared owner must keep the other owner's range
    // intact even if byte runs are expanded for the legacy conflict check.
    put(dir/"B.h",R"(struct ShapeB { int y[8]{8,7,6,5,4,3,2,1}; char label[8]="xyz"; };)");frontend shape_repeat(manifest);std::unique_ptr<header_compilation> repeated_shape;
    require_stage(compile_headers(shape_repeat.c,shape_repeat.p,shape_repeat.f,op,shape_repeat.d,repeated_shape),shape_repeat.d,"construction shape repeat");
    require(repeated_shape->path_program(shape_a).size()==9&&repeated_shape->path_program(shape_b).size()==12&&repeated_shape->bulk_expanded_prior==1,"shared repeat isolation");
    std::cout<<"HEADER_STRUCTURAL_PROGRAM_CONTRACT_PASS hits=1 shared_ops=9 distinct_roots=1 repeat=1\n";

    // Exercise the actual WHO domain: a negative scope lookup must change
    // immediately after declaration, and nearest shadow wins across kinds/growth.
    string_table names;identity_space ids(names);
    auto make_name=[&](std::string_view n){string_id id;require(succeeded(names.intern(n,id)),"identity name");return id;};
    auto declare=[&](identity_ref parent,string_id n,identity_kind k){identity_ref id;require(succeeded(ids.resolve(parent,n,k,id)),"identity declaration");return id;};
    const auto shared=make_name("Shared"),scope_name=make_name("Scope"),deep_name=make_name("Deep");
    const auto global=declare(ids.root(),shared,identity_kind::type);
    const auto scope_id=declare(ids.root(),scope_name,identity_kind::namespace_scope);
    const auto deep=declare(scope_id,deep_name,identity_kind::type);
    std::uint64_t scopes=0,probes=0;
    require(ids.find_visible(deep,shared,identity_kind::type,&scopes,&probes)==global&&scopes==3&&probes==2,"scope mask skips impossible probe");
    require(!ids.find_visible(deep,shared,identity_kind::object),"negative kind");
    const auto local=declare(scope_id,shared,identity_kind::type);
    const auto obj=declare(deep,shared,identity_kind::object);
    require(ids.find_visible(deep,shared,identity_kind::type)==local&&ids.find_visible(deep,shared,identity_kind::object)==obj,"shadow after insertion");
    for(unsigned i=0;i<2048;++i)declare(scope_id,make_name("N"+std::to_string(i)),identity_kind::type);
    require(ids.find_visible(deep,shared,identity_kind::type)==local&&ids.find_visible(deep,shared,identity_kind::object)==obj,"mask survives growth");
    require(ids.find(ids.root(),shared,identity_kind::type)==global&&ids.find_visible(ids.root(),shared,identity_kind::type)==global,"root lookup");
    require(wp.input.identifier_hits>0&&wp.input.identifier_misses>0&&wp.input.identifier_hits+wp.input.identifier_misses==wp.input.identifier.calls&&wp.visible_index_probes<wp.visible_probes,"identity counters");
    // Equal prefix, suffix and length deliberately collide in the identifier cache.
    // Full equality must distinguish both names, including after macro substitution.
    put(dir/"A.h","struct ABCD_1111_WXYZ { int a; }; struct ABCD_2222_WXYZ { float b; };\n");
    put(dir/"B.h","#define MAC ABCD_1111_WXYZ\nstruct Collision { MAC a; ABCD_2222_WXYZ b; MAC c; ABCD_2222_WXYZ d; };\n");
    frontend collision(manifest);std::unique_ptr<header_compilation> coll;
    require_stage(compile_headers(collision.c,collision.p,collision.f,op,collision.d,coll),collision.d,"identifier collision");
    const auto ci=coll->identities.find(coll->identities.root(),coll->strings.find("Collision"),identity_kind::type);
    const auto cf=coll->types.members(ci);require(cf.size()==4&&cf[0].type==cf[2].type&&cf[1].type==cf[3].type&&cf[0].type!=cf[1].type,"exact identifier equality");
    std::cout<<"HEADER_IDENTITY_EXECUTION_CONTRACT_PASS masks=1 shadow=1 growth=1 collision=1 macro=1\n";
    std::cout<<"HEADER_COMPILER_DECLARATIONS_CONTRACT_PASS\nHEADER_COMPILER_TEMPLATES_CONTRACT_PASS requests=5 replays=3 hits=2\n";}
}
int main(int argc,char** argv){try{if(argc==1)contract();else if(argc==2)compile(path(argv[1]));else if(argc==3&&std::string_view(argv[1])=="--audit")compile(path(argv[2]),true);else if(argc==3&&std::string_view(argv[1])=="--audit-shared")compile(path(argv[2]),true,semantic_program_mode::selective);else if(argc==3&&std::string_view(argv[1])=="--profile")real_project(path(argv[2]),semantic_program_mode::direct,true);else if(argc==3&&std::string_view(argv[1])=="--profile-shared")real_project(path(argv[2]),semantic_program_mode::selective,true);else if(argc==3&&std::string_view(argv[1])=="--project-shared")real_project(path(argv[2]),semantic_program_mode::selective);else if(argc==3&&std::string_view(argv[1])=="--census")structural_census(path(argv[2]));else if(argc==3&&std::string_view(argv[1])=="--cpu-loop")cpu_loop(path(argv[2]));else if(argc==3&&std::string_view(argv[1])=="--cpu-phases")cpu_phases(path(argv[2]));else if(argc==3&&std::string_view(argv[1])=="--header-input")header_input(path(argv[2]));else if(argc==3&&std::string_view(argv[1])=="--prepare-only")prepare_only(path(argv[2]));else if(argc==3&&std::string_view(argv[1])=="--project")real_project(path(argv[2]));else throw std::runtime_error("args: [project.json] or --prepare-only project.json");return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
