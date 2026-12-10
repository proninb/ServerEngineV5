#include "project/semantic/header_compiler.hpp"
#include "project/physical/structural_physical20b.hpp"
#include "project/physical/binding_diagnostics20b4.hpp"
#include "project/physical/binding_classification20b5.hpp"
#include <iomanip>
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
#include <charconv>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <map>
#include <utility>
// Diagnostic-only normalization. No G mutation, global Graph, or production dependency.
namespace audit15c {
inline std::string hex(std::string_view s){static constexpr char alphabet[]="0123456789abcdef";std::string out;out.reserve(s.size()*2);for(unsigned char c:s){out+=alphabet[c>>4];out+=alphabet[c&15];}return out;}
inline std::string escaped(std::string_view s){std::string out;for(unsigned char c:s){if(c=='%'||c=='\t'||c=='\r'||c=='\n'||c==0){out+='%';out+=hex(std::string_view(reinterpret_cast<const char*>(&c),1));}else out+=static_cast<char>(c);}return out;}
inline std::string path_name(const std::filesystem::path& p){const auto u=p.lexically_normal().generic_u8string();return std::string(u.begin(),u.end());}
inline std::uint32_t slot_text(std::string_view name,std::string_view prefix){if(!name.starts_with(prefix)||name.back()!='>')throw std::runtime_error("invalid internal WHO spelling");const auto text=name.substr(prefix.size(),name.size()-prefix.size()-1);std::uint32_t id=0;auto r=std::from_chars(text.data(),text.data()+text.size(),id);if(r.ec!=std::errc{}||r.ptr!=text.data()+text.size()||!id)throw std::runtime_error("invalid internal WHO slot");return id;}
template<class Ids,class Strings,class FilePath> class names {
    const Ids& ids;const Strings& strings;FilePath file_path;std::vector<std::string> cache;
public:
    names(const Ids& i,const Strings& s,FilePath p):ids(i),strings(s),file_path(p),cache(i.size()+1){}
    template<class Who> const std::string& get(Who id,unsigned depth=0){
        if(!id||id.slot()>=cache.size()||depth>=256)throw std::runtime_error("invalid WHO/depth in audit");
        auto& value=cache[id.slot()];if(id==ids.root())return value;if(!value.empty())return value;
        cw::server::identity_record r;if(!ids.record(id,r))throw std::runtime_error("WHO record unavailable");auto spelling=strings.get(r.name);std::string normalized;
        if(spelling.starts_with("<static-root:")){normalized="<static-file:"+hex(file_path(slot_text(spelling,"<static-root:")))+">";}
        else if(spelling.starts_with("<literal:")){auto n=slot_text(spelling,"<literal:");if(n>strings.size())throw std::runtime_error("literal WHO outside string table");normalized="<literal-bytes:"+hex(strings.spelling(n))+">";}
        else normalized=escaped(spelling);
        value=get(r.parent,depth+1)+"/"+normalized;return value;
    }
};
inline std::string step(unsigned kind,std::uint64_t value){return std::to_string(kind)+"="+std::to_string(value)+",";}
inline std::uint64_t fingerprint(std::string_view bytes){std::uint64_t h=14695981039346656037ull;for(unsigned char c:bytes){h^=c;h*=1099511628211ull;}return h;}
class output {
    std::map<char,std::uint64_t> counts;
public:
    template<class... T> void row(char tag,const T&... items){std::cout<<tag;((std::cout<<'\t'<<items),...);std::cout<<'\n';++counts[tag];}
    void root(char kind,std::uint32_t ordinal,std::string_view path,std::string_view bytes){row('F',kind,ordinal,hex(path),bytes.size(),fingerprint(bytes));}
    void finish(){std::cout<<"Z";for(auto [tag,count]:counts)std::cout<<'\t'<<tag<<'='<<count;std::cout<<'\n';std::cout.flush();if(!std::cout)throw std::runtime_error("audit output write failed");}
};
// Type-owned relative rules only. Direct member_binding and object_binding
// values remain a separate D domain. Children encode by-value containment.
struct rule {std::string target,referent,absolute;};
struct child {std::uint32_t type;unsigned kind;std::uint64_t ordinal,repeat;};
struct plan {std::vector<rule> rules;std::vector<child> children;};
template<class Load> class expander {
    Load load;
    struct entry {plan program;unsigned state=0;}; // 1 visiting, 2 irrelevant, 3 relevant
    std::map<std::uint32_t,entry> plans; // references remain stable across recursion
    std::uint64_t visited=0;
    bool relevant(std::uint32_t type,unsigned depth=0){
        if(depth>=128)throw std::runtime_error("audit containment depth exceeded");
        auto& e=plans[type];if(e.state==1)throw std::runtime_error("recursive by-value type in audit");if(e.state)return e.state==3;
        e.state=1;e.program=load(type);bool result=!e.program.rules.empty();
        for(const auto& c:e.program.children){if(!c.repeat)throw std::runtime_error("zero containment extent");if(relevant(c.type,depth+1))result=true;}
        e.state=result?3:2;return result;
    }
    template<class Emit> void visit(std::uint32_t type,const std::string& prefix,const std::string& who,std::unordered_set<std::string>& claimed,Emit& emit,unsigned depth){
        if(depth>=128)throw std::runtime_error("audit expansion depth exceeded");
        const auto& p=plans.at(type).program;
        for(const auto& r:p.rules){auto target=prefix+r.target;if(claimed.insert(target).second){emit(who,target,r.absolute.empty()?who:r.absolute,r.absolute.empty()?prefix+r.referent:r.referent);++visited;}}
        for(const auto& c:p.children){if(plans.at(c.type).state!=3)continue;for(std::uint64_t i=0;i<c.repeat;++i){const auto next=c.kind?prefix+step(c.kind,c.ordinal+i):prefix;visit(c.type,next,who,claimed,emit,depth+1);}}
    }
public:
    explicit expander(Load l):load(l){}
    template<class Emit> void object(std::uint32_t type,const std::string& who,std::unordered_set<std::string>& claimed,Emit emit){if(relevant(type))visit(type,"",who,claimed,emit,0);}
    std::uint64_t emitted()const{return visited;}
};
}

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

// Test/oracle driver only. No new production Graph or dense binding expansion.
void source15_diagnostics(const diagnostic_collection& d){
    for(const auto& item:d.records())std::cout<<"E "<<item.id.value()<<" "<<item.detail<<" @ "<<item.location.offset<<'\n';
}
void source15_audit(const fs::path& manifest){
    frontend f(manifest,8);std::unique_ptr<header_compilation> m;
    const auto status=compile_project_semantics(f.c,f.p,f.f,op,f.d,m);
    if(!succeeded(status)){require(!m,"failed Source published G");source15_diagnostics(f.d);if(f.d.empty())throw std::runtime_error("Source failed without diagnostic");return;}
    require(bool(m),"unified model");rows r;
    for(std::uint32_t i=1;i<=m->objects.object_count();++i){
        const auto* o=m->objects.object(i);require(o!=nullptr,"object slot");if(o->state&semantic_objects::internal_static)continue;
        const auto value=m->objects.construction(i);r.add("O ",who_name(*m,o->who)," ",shape(*m,o->type)," ",unsigned((o->state&semantic_objects::explicit_initial)!=0)," ",static_cast<unsigned>(value.kind)," ",value.bits()," ",value.operand);
    }
    for(const auto& c:m->contributions){
        if(c.kind!=header_contribution_kind::object||std::find(f.c.sources().begin(),f.c.sources().end(),c.root)==f.c.sources().end())continue;
        const auto* file=f.c.find(c.location.file);require(file!=nullptr,"Source contribution file");
        r.add("P ",who_name(*m,c.who)," ",file->path.filename().string());
        const auto content=f.c.snapshot(c.location.file);require(c.location.range.offset<=content.size()&&c.location.range.length<=content.size()-c.location.range.offset,"Source contribution range");
        identity_record identity;require(m->identities.record(c.who,identity),"Source contribution WHO");
        require(content.substr(c.location.range.offset,c.location.range.length)==m->strings.get(identity.name),"Source object name provenance");
    }
    require(m->objects.initializations().empty(),"15A must not expand type programs");r.write();
}
// Same complete Header projection through the new unified operation, on a
// fixture with empty Source roots. No Source objects are expected here.
void source15_unified_audit(const fs::path& manifest){
    frontend f(manifest);std::unique_ptr<header_compilation> m;
    require_stage(compile_project_semantics(f.c,f.p,f.f,op,f.d,m),f.d,"unified Header audit");
    require(m&&f.d.empty(),"unified Header model");for(auto id:f.c.headers())std::cout<<"F "<<id.value()<<'\n';project(*m);audit_bindings(*m);
}
void source15_project(const fs::path& manifest){
    frontend f(manifest,8);std::unique_ptr<header_compilation> m;project_semantic_profile p;
    const auto status=compile_project_semantics(f.c,f.p,f.f,op,f.d,m,&p);
    if(!succeeded(status)){require(!m,"failed project published G");source15_diagnostics(f.d);if(f.d.empty())throw std::runtime_error("Source failed without diagnostic");return;}
    require(bool(m),"unified project");
    std::cout<<std::fixed<<std::setprecision(4)<<"SOURCE15_PROJECT_PASS header_ms="<<p.header_ms<<" source_ms="<<p.source_ms<<" header_objects="<<p.header_objects<<" objects="<<m->objects.object_count()<<" header_types="<<p.header_types<<" types="<<m->types.size()<<" header_template_replays="<<p.header_template_replays<<" template_replays="<<m->template_replays<<" template_requests="<<m->template_requests<<" template_hits="<<m->template_hits<<" sparse_initializations="<<m->objects.initializations().size()<<'\n';
}
void source15_contract(const fs::path& manifest){
    const auto dir=manifest.parent_path();
    const auto compile_into=[&](std::unique_ptr<header_compilation>& m,bool ok){
        frontend f(manifest,2);const auto result=compile_project_semantics(f.c,f.p,f.f,op,f.d,m);
        if(ok)require_stage(result,f.d,"unified semantic compile");
        else{require(!succeeded(result)&&!m,"single-current Source failure");require(f.d.records().size()==1&&f.d.records()[0].id.value()==2025,"Source diagnostic");}
    };
    std::unique_ptr<header_compilation> m;compile_into(m,true);
    const auto find=[&](std::string_view n){return m->identities.find(m->identities.root(),m->strings.find(n),identity_kind::object);};
    const auto* a=m->objects.object(m->objects.find_object(find("A")));const auto* b=m->objects.object(m->objects.find_object(find("B")));const auto* c=m->objects.object(m->objects.find_object(find("C")));
    require(a&&b&&c&&a->who!=b->who&&a->type==b->type&&a->type!=c->type,"canonical template type / individual WHO");
    require(m->template_replays==2&&m->template_hits>=2,"one specialization replay per exact type");
    const auto* arr=m->objects.object(m->objects.find_object(find("Matrix")));require(arr!=nullptr,"array object");
    const auto* outer=m->types.derived(arr->type);require(outer&&outer->extent==2,"outer extent");const auto* inner=m->types.derived(outer->child);require(inner&&inner->extent==3,"inner extent");
    require(m->objects.initializations().empty(),"no instance expansion");
    // Source failure must invalidate prior successful G; retry uses a fresh G.
    put(dir/"B.page","int duplicate; int duplicate;\n");compile_into(m,false);
    put(dir/"A.page","int Replacement = 7;\n");put(dir/"B.page","");compile_into(m,true);
    require(find("Replacement")&&!find("A"),"retry removed old WHO");
    put(dir/"B.page","Replacement.nope = 8;\n");compile_into(m,false);
    // A new specialization from Source must use the Header definition root,
    // including its internal-static namespace, not the Source request root.
    put(dir/"A.h","static int Shared = 5; template<class T> struct StaticRef { int& input = Shared; T value; };\n");
    put(dir/"A.page","StaticRef<int> X;\n");put(dir/"B.page","");compile_into(m,true);
    const auto* x=m->objects.object(m->objects.find_object(find("X")));require(x!=nullptr,"Source static template object");
    const auto who=identity_ref::from_raw(0x80000000u|x->type.payload());const auto value=m->types.construction(who,0);
    require(value.kind==semantic_value_kind::object_binding,"template Header static binding");
    const auto* shared=m->objects.object(m->objects.find_object(identity_ref::from_raw(value.operand)));
    require(shared&&(shared->state&semantic_objects::internal_static)&&m->objects.construction(m->objects.find_object(shared->who)).bits()==5,"template static target identity");
    bool definition_in_header=false,object_in_source=false;
    for(const auto& co:m->contributions){
        if(co.who==who&&co.kind==header_contribution_kind::definition)definition_in_header|=co.root==co.location.file;
        if(co.who==x->who&&co.kind==header_contribution_kind::object)object_in_source|=co.root==co.location.file;
    }
    require(definition_in_header&&object_in_source,"template definition and source declaration provenance");
    std::cout<<"SOURCE15_SINGLE_CURRENT_PASS failure=2 retry=1 canonical_template=1 no_instance_expansion=1\n";
}

// Cross-root nested Source replay, including exact internal-static binding.
void source_context_contract(const fs::path& manifest){
    frontend f(manifest,2);std::unique_ptr<header_compilation> m;
    require_stage(compile_project_semantics(f.c,f.p,f.f,op,f.d,m),f.d,"nested Source context");
    require(m&&f.d.empty(),"nested Source G");
    const auto find_object=[&](std::string_view n){return m->objects.object(m->objects.find_object(m->identities.find(m->identities.root(),m->strings.find(n),identity_kind::object)));};
    const auto* x=find_object("X");const auto* z=find_object("Z");const auto* y=find_object("Y");
    require(x&&y&&z&&x->who!=z->who&&x->type==z->type,"nested object identity");
    const auto who=[](semantic_type_ref t){return identity_ref::from_raw(0x80000000u|t.payload());};
    const auto outer=who(x->type);const auto fields=m->types.members(outer);
    require(fields.size()==2,"outer fields");const auto inner=who(fields[0].type);
    const auto static_value=[&](identity_ref owner,std::uint32_t member){
        const auto v=m->types.construction(owner,member);require(v.kind==semantic_value_kind::object_binding,"nested static binding");
        const auto slot=m->objects.find_object(identity_ref::from_raw(v.operand));const auto* obj=m->objects.object(slot);
        require(obj&&(obj->state&semantic_objects::internal_static),"nested static identity");return m->objects.construction(slot).bits();
    };
    require(static_value(inner,0)==5&&static_value(outer,1)==7&&static_value(who(y->type),0)==5,"definition root restored after nested replay");
    require(m->template_replays==3&&m->objects.initializations().empty(),"exact replay count, no instance expansion");
    bool inner_root=false,outer_root=false;
    for(const auto& co:m->contributions){
        if(co.kind!=header_contribution_kind::definition)continue;
        const auto* file=f.c.find(co.root);require(file!=nullptr,"definition root");
        if(co.who==inner)inner_root|=file->path.filename()=="A.h"&&co.root==co.location.file;
        if(co.who==outer)outer_root|=file->path.filename()=="B.h"&&co.root==co.location.file;
    }
    require(inner_root&&outer_root,"nested definition provenance");
    std::cout<<"SOURCE_CONTEXT_ISOLATION_PASS replay=3 static_roots=2 restore=1\n";
}
// Measure the actual unified API's Header interval even when the subsequent
// Source grammar rejects the real project. No failed G may escape.
void source_header_phase(const fs::path& manifest){
    frontend f(manifest,8);std::unique_ptr<header_compilation> m;project_semantic_profile p;
    const auto status=compile_project_semantics(f.c,f.p,f.f,op,f.d,m,&p);
    const bool ok=succeeded(status);require(ok?bool(m):!m,"unified publication boundary");
    require(p.header_ms>0&&p.header_types>0,"unified Header phase did not finish");
    if(!ok)require(f.d.records().size()==1,"expected Source boundary diagnostic");
    std::cout<<std::fixed<<std::setprecision(4)<<"UNIFIED_HEADER_PHASE_PASS header_ms="<<p.header_ms<<" header_types="<<p.header_types<<" header_objects="<<p.header_objects<<" header_template_replays="<<p.header_template_replays<<" source_completed="<<unsigned(ok)<<'\n';
    if(!ok)source15_diagnostics(f.d);
}

// Normalize endpoint paths by kind and ordinal, not packed offsets or slots.
std::string source15b_endpoint(const header_compilation& m,semantic_endpoint e){
    std::string s=who_name(m,e.object)+":";
    const auto append=[&](semantic_step x){s+=std::to_string(static_cast<unsigned>(x.kind));s+='=';s+=std::to_string(x.value);s+=',';};
    if(e.member.is_member())append({e.member.payload(),semantic_step_kind::member,{}});
    else{require(e.member.is_path(),"canonical endpoint tag");const auto* o=m.objects.object(m.objects.find_object(e.object));const auto* p=m.objects.path(e.member.payload());require(o&&p&&p->root==o->type,"canonical endpoint root");auto steps=m.objects.steps(e.member.payload());semantic_type_ref leaf;require(m.objects.resolve_path(o->type,steps,leaf)&&leaf==p->value,"canonical endpoint exact leaf");for(const auto& x:steps)append(x);}
    return s;
}
void source15b_audit(const fs::path& manifest){
    frontend f(manifest,8);std::unique_ptr<header_compilation> m;
    const auto status=compile_project_semantics(f.c,f.p,f.f,op,f.d,m);
    if(!succeeded(status)){require(!m&&f.d.records().size()==1,"failed Source publication/diagnostic");source15_diagnostics(f.d);return;}
    require(m&&!f.d.has_errors(),"unified Source result");rows r;
    for(std::uint32_t i=1;i<=m->objects.object_count();++i){const auto* o=m->objects.object(i);require(o!=nullptr,"object slot");if(o->state&semantic_objects::internal_static)continue;
        const auto value=m->objects.construction(i);r.add("O ",who_name(*m,o->who)," ",shape(*m,o->type)," ",unsigned((o->state&semantic_objects::explicit_initial)!=0)," ",static_cast<unsigned>(value.kind)," ",value.bits()," ",value.operand);}
    for(const auto& w:m->objects.initializations())r.add("I ",source15b_endpoint(*m,w.target)," ",static_cast<unsigned>(w.value.kind)," ",w.value.bits()," ",w.value.operand);
    const auto links=m->objects.explicit_links();for(const auto& link:links)r.add("L ",source15b_endpoint(*m,link.target)," ",source15b_endpoint(*m,link.source));
    std::vector<std::string> provenance;
    const auto file_name=[&](file_id id){const auto* file=f.c.find(id);require(file!=nullptr,"Source provenance file");return file->path.filename().string();};
    for(const auto& c:m->contributions)if(c.kind==header_contribution_kind::object&&std::find(f.c.sources().begin(),f.c.sources().end(),c.root)!=f.c.sources().end())provenance.push_back("P "+who_name(*m,c.who)+" "+file_name(c.location.file));
    for(const auto& event:m->source_writes){
        require(event.root==event.location.file,"fixture Source root/location");
        const auto bytes=f.c.snapshot(event.location.file);require(event.location.range.offset<=bytes.size()&&event.location.range.length<=bytes.size()-event.location.range.offset,"Source write range");
        if(event.link_slot){require(event.link_slot<=links.size()&&links[event.link_slot-1].target==event.target&&m->objects.link_at(event.target)==event.link_slot,"stable link slot");provenance.push_back("R "+source15b_endpoint(*m,event.target)+" "+file_name(event.location.file));}
        else{require(m->objects.initialization_at(event.target)!=nullptr,"stable write target");provenance.push_back("P "+who_name(*m,event.target.object)+" "+file_name(event.location.file));}
    }
    std::sort(provenance.begin(),provenance.end());provenance.erase(std::unique(provenance.begin(),provenance.end()),provenance.end());for(const auto& line:provenance)r.add(line);
    std::size_t n=0;for(const auto& d:f.d.records()){require(d.id.value()==2034,"expected Source warning");r.add("W ",++n," ",d.location.file.filename().string()," ",d.location.offset," ",d.location.length," ",d.detail);}
    require(n==m->source_warnings.size(),"Source warning capture");r.write();
}
void source15b_structural(const fs::path& manifest){
    frontend f(manifest,2);std::unique_ptr<header_compilation> m;require_stage(compile_project_semantics(f.c,f.p,f.f,op,f.d,m),f.d,"structural Source");
    const auto who=[&](std::string_view n,identity_kind k){return m->identities.find(m->identities.root(),m->strings.find(n),k);};
    const auto type=who("Block",identity_kind::type);require(m->types.construction(type,1).kind==semantic_value_kind::member_binding,"type-owned direct binding retained");
    require(m->binding_program(type).size()==1,"type-owned nested binding retained");
    require(m->objects.object_count()==3&&m->objects.explicit_links().size()==1&&m->objects.initializations().empty(),"only explicit overrides in G");
    const auto& link=m->objects.explicit_links().front();require(link.target.object==who("B",identity_kind::object)&&link.source.object==who("A",identity_kind::object),"explicit override correct WHO");
    require(m->objects.link_at(link.target)==1&&m->source_writes.size()==1,"one explicit stable slot");
    require(!m->objects.link_at({who("C",identity_kind::object),link.target.member}),"no implicit instance expansion");
    std::cout<<"SOURCE15B_STRUCTURAL_PASS objects=3 implicit_programs=2 explicit_links=1\n";
}
void source15b_project(const fs::path& manifest){
    frontend f(manifest,8);std::unique_ptr<header_compilation> m;project_semantic_profile p;
    const auto status=compile_project_semantics(f.c,f.p,f.f,op,f.d,m,&p);
    if(!succeeded(status)){require(!m&&f.d.records().size()==1,"failed G / missing Source diagnostic");std::cout<<std::fixed<<std::setprecision(4)<<"SOURCE15B_BOUNDARY header_ms="<<p.header_ms<<" header_types="<<p.header_types<<'\n';source15_diagnostics(f.d);const auto& where=f.d.records().front().location;std::cout<<"LOCATION "<<where.file.string()<<":"<<where.line<<":"<<where.column<<" length="<<where.length<<'\n';return;}
    require(m&&!f.d.has_errors(),"Source completed without G");std::cout<<std::fixed<<std::setprecision(4)<<"SOURCE15B_PROJECT_PASS header_ms="<<p.header_ms<<" source_ms="<<p.source_ms<<" objects="<<m->objects.object_count()<<" types="<<m->types.size()<<" explicit_links="<<m->objects.explicit_links().size()<<" initializations="<<m->objects.initializations().size()<<" statements="<<m->source_writes.size()<<" warnings="<<m->source_warnings.size()<<" canonical_paths="<<m->objects.canonical_path_count()<<'\n';
}

// This is appended to the test executable only. The 15B compiler is unchanged.
void source15c_full(const fs::path& manifest){
    frontend f(manifest,8);std::unique_ptr<header_compilation> m;project_semantic_profile p;
    require_stage(compile_project_semantics(f.c,f.p,f.f,op,f.d,m,&p),f.d,"15C full semantic compilation");require(m&&!f.d.has_errors(),"15C no candidate");
    const auto file_path=[&](std::uint32_t id){const auto* file=f.c.find(file_id{id});require(file!=nullptr,"audit file id");return audit15c::path_name(file->path);};
    audit15c::names names(m->identities,m->strings,file_path);audit15c::output out;
    const auto& types=m->types;const auto& objects=m->objects;
    std::unordered_map<std::uint32_t,semantic_type_ref> type_refs;
    auto remember=[&](semantic_type_ref t){require(bool(t),"invalid audit type");type_refs.emplace(t.value(),t);return t.value();};
    const auto named=[](semantic_type_ref t){return t.kind()==semantic_type_kind::named?identity_ref::from_raw(0x80000000u|t.payload()):identity_ref{};};
    auto value=[&](semantic_value v){return std::to_string(static_cast<unsigned>(v.kind))+"\t"+std::to_string(v.bits())+"\t"+(v.kind==semantic_value_kind::object_binding?names.get(identity_ref::from_raw(v.operand)):std::to_string(v.operand));};
    auto path_text=[&](semantic_type_ref root,semantic_endpoint_ref e){
        std::vector<semantic_step> steps;require(bool(e),"invalid endpoint");
        if(e.is_member())steps.push_back({e.payload(),semantic_step_kind::member,{}});
        else if(e.is_pair()){steps.push_back(e.pair_step(0));steps.push_back(e.pair_step(1));}
        else{require(e.is_path(),"invalid endpoint kind");const auto* pth=objects.path(e.payload());require(pth&&pth->root==root,"endpoint root differs");steps=objects.steps(e.payload());semantic_type_ref leaf;require(objects.resolve_path(root,steps,leaf)&&leaf==pth->value,"endpoint leaf differs");}
        if(!e.is_path()){semantic_type_ref leaf;require(objects.resolve_path(root,steps,leaf),"invalid inline endpoint path");}
        std::string result;for(const auto& s:steps)result+=audit15c::step(static_cast<unsigned>(s.kind),s.value);return result;
    };
    const auto type_shape=[&](auto&& self,semantic_type_ref type,unsigned depth)->std::string{
        require(depth<128,"audit type depth");if(type.kind()==semantic_type_kind::intrinsic)return "i"+std::to_string(type.payload());if(type.kind()==semantic_type_kind::named)return "n"+names.get(named(type));const auto* d=types.derived(type);require(d!=nullptr,"invalid audit derived type");return "d"+std::to_string(static_cast<unsigned>(d->kind))+":"+std::to_string(d->extent)+"("+self(self,d->child,depth+1)+")";
    };
    // Precompute only diagnostic names and local shapes; no instance expansion in G.
    auto ep=[&](semantic_endpoint e){const auto* o=objects.object(objects.find_object(e.object));require(o!=nullptr&&!e.member.is_pair(),"invalid canonical object endpoint");return path_text(o->type,e.member);};
    auto emit=[&](const std::string& target,const std::string& tp,const std::string& source,const std::string& sp){out.row('L',target,tp,source,sp);};
    std::vector<std::unordered_set<std::string>> overrides(objects.object_count()+1);
    for(const auto& link:objects.explicit_links()){
        auto target=ep(link.target);const auto slot=objects.find_object(link.target.object);require(slot&&overrides[slot].insert(target).second,"duplicate explicit target");emit(names.get(link.target.object),target,names.get(link.source.object),ep(link.source));
    }
    const auto load=[&](std::uint32_t raw){
        const auto t=type_refs.at(raw);audit15c::plan result;
        if(const auto* d=types.derived(t)){
            if(d->kind==semantic_derived_kind::bounded_array)result.children.push_back({remember(d->child),2,0,d->extent});
            else if(d->kind==semantic_derived_kind::const_qualified||d->kind==semantic_derived_kind::volatile_qualified)result.children.push_back({remember(d->child),0,0,1});
        }else if(const auto id=named(t);id){
            for(const auto& r:m->binding_program(id)){
                auto sr=t;std::string absolute;if(r.static_referent){const auto* o=objects.object(objects.find_object(r.static_referent));require(o!=nullptr,"missing static referent");sr=o->type;absolute=names.get(o->who);}
                result.rules.push_back({path_text(t,r.target_path),path_text(sr,r.referent_path),std::move(absolute)});
            }
            std::uint64_t i=0;for(const auto& b:types.bases(id))result.children.push_back({remember(types.named(b.who)),3,i++,1});
            i=0;for(const auto& field:types.members(id))result.children.push_back({remember(field.type),1,i++,1});
        }return result;
    };
    audit15c::expander expand(load);std::size_t internal_writes=0;
    for(std::uint32_t slot=1;slot<=objects.object_count();++slot){const auto* obj=objects.object(slot);require(obj!=nullptr,"object slot missing");const bool internal=(obj->state&semantic_objects::internal_static)!=0;
        out.row('O',names.get(obj->who),type_shape(type_shape,obj->type,0),unsigned(internal),unsigned((obj->state&semantic_objects::explicit_initial)!=0),value(objects.construction(slot)));
        // V4 applies Header relative programs only to objects created in Source roots.
        if(!internal){auto claimed=std::move(overrides[slot]);expand.object(remember(obj->type),names.get(obj->who),claimed,emit);}
    }
    for(const auto& w:objects.initializations()){
        const auto* obj=objects.object(objects.find_object(w.target.object));require(obj!=nullptr,"initialization object missing");
        if(obj->state&semantic_objects::internal_static){++internal_writes;continue;} // backing byte packing is a separate Header qualification
        out.row('I',names.get(w.target.object),ep(w.target),value(w.value));
    }
    // Ordinal endpoint comparison requires identical Type/member/base shapes.
    for(std::uint32_t i=1;i<=m->identities.size();++i){
        const auto id=m->identities.at_slot(i);if(id.kind()!=identity_kind::type)continue;const auto* type=types.find(id);if(!type)continue;
        const auto& owner=names.get(id);out.row('T',owner,static_cast<unsigned>(type->kind),static_cast<unsigned>(type->record_kind),unsigned(type->defined),unsigned(type->polymorphic),static_cast<unsigned>(type->storage),unsigned(type->enum_flags),type->index_member);
        std::uint32_t j=0;for(const auto& b:types.bases(id))out.row('B',owner,j++,names.get(b.who),static_cast<unsigned>(b.access),unsigned(b.flags));
        j=0;for(const auto& field:types.members(id)){
            const auto origin=std::uint32_t(field.origin[0])|(std::uint32_t(field.origin[1])<<8)|(std::uint32_t(field.origin[2])<<16);
            out.row('M',owner,j,audit15c::escaped(m->strings.get(field.name)),type_shape(type_shape,field.type,0),static_cast<unsigned>(field.access),origin);
            const auto v=types.construction(id,j);if(v.kind==semantic_value_kind::member_binding||v.kind==semantic_value_kind::object_binding)out.row('D',owner,j,value(v));++j;
        }
    }
    const auto sources=f.c.sources();std::unordered_set<std::uint32_t> source_ids;for(auto id:sources)source_ids.insert(id.value());
    auto source_file=[&](file_id id){return source_ids.contains(id.value());};
    for(const auto& c:m->contributions)if(c.kind==header_contribution_kind::object&&source_file(c.root))out.row('P',names.get(c.who),audit15c::hex(file_path(c.location.file.value())));
    for(const auto& e:m->source_writes){if(e.link_slot){const auto links=objects.explicit_links();require(e.link_slot<=links.size()&&links[e.link_slot-1].target==e.target,"source link provenance slot");out.row('R',names.get(e.target.object),ep(e.target),audit15c::hex(file_path(e.location.file.value())));}else out.row('P',names.get(e.target.object),audit15c::hex(file_path(e.location.file.value())));}
    std::uint32_t n=0;for(const auto& d:f.d.records()){require(d.id.value()==2034,"unexpected Source warning");out.row('W',++n,audit15c::hex(audit15c::path_name(d.location.file)),d.location.offset,d.location.length,audit15c::escaped(d.detail));}
    n=0;for(auto id:f.c.headers())out.root('H',++n,file_path(id.value()),f.c.snapshot(id));n=0;for(auto id:sources)out.root('S',++n,file_path(id.value()),f.c.snapshot(id));
    std::cerr<<"V5_FULL_AUDIT_METRICS header_ms="<<p.header_ms<<" source_ms="<<p.source_ms<<" objects="<<objects.object_count()<<" explicit_links="<<objects.explicit_links().size()<<" expanded_relative_links="<<expand.emitted()<<" initializations="<<objects.initializations().size()<<" internal_writes_excluded="<<internal_writes<<'\n';out.finish();
}

// Diagnostic driver only; all expensive inspection is outside compile timing.
template<class Log> std::size_t source17_capacity(const Log& x){
    if constexpr(requires {x.capacity_bytes();})return x.capacity_bytes();
    else return x.capacity()*sizeof(header_contribution);
}
void source16_phases(const fs::path& manifest,unsigned rounds){
    frontend f(manifest,8);
    // Prove the exact reused frontend snapshots, not a separate audit process.
    const auto input_proof=[&](char kind,const auto& roots){
        std::uint32_t ordinal=0;
        for(const auto id:roots){const auto* file=f.c.find(id);require(file!=nullptr,"16 root file");
            const auto bytes=f.c.snapshot(id);
            std::cout<<"SOURCE16_INPUT\t"<<kind<<'\t'<<++ordinal<<'\t'<<audit15c::hex(audit15c::path_name(file->path))<<'\t'<<bytes.size()<<'\t'<<audit15c::fingerprint(bytes)<<'\n';
        }
    };
    input_proof('H',f.c.headers());input_proof('S',f.c.sources());
    using clock=std::chrono::steady_clock;
    for(unsigned i=0;i<rounds;++i){
        f.d.clear();std::unique_ptr<header_compilation> m;project_semantic_profile p;
        const auto start=clock::now();
        require_stage(compile_project_semantics(f.c,f.p,f.f,op,f.d,m,&p),f.d,"16 Source compilation");
        const auto end=clock::now();require(m&&!f.d.has_errors(),"16 complete candidate required");
        const auto& o=m->objects;
        std::cout<<std::fixed<<std::setprecision(6)<<"SOURCE16_PHASE round="<<i<<" header_ms="<<p.header_ms<<" source_ms="<<p.source_ms
            <<" compile_ms="<<std::chrono::duration<double,std::milli>(end-start).count()
            <<" objects="<<o.object_count()<<" types="<<m->types.size()<<" explicit_links="<<o.explicit_links().size()
            <<" initializations="<<o.initializations().size()<<" statements="<<m->source_writes.size()<<" warnings="<<m->source_warnings.size()
            <<" canonical_paths="<<o.canonical_path_count()<<" contributions="<<m->contributions.size()
            <<" object_storage_bytes="<<o.storage_bytes()<<" source_write_capacity_bytes="<<m->source_writes.capacity()*sizeof(source_write_event)
            <<" contribution_capacity_bytes="<<source17_capacity(m->contributions)<<'\n';
        if(i+1==rounds){
            std::uint64_t direct_targets=0,path_targets=0,link_events=0,replaced=0,same_who=0,same_type=0,adjacent=0;
            identity_ref prior_who{};semantic_type_ref prior_type{};
            for(const auto& w:m->source_writes){
                if(w.target.member.is_member())++direct_targets;else if(w.target.member.is_path())++path_targets;else throw std::runtime_error("16 invalid target");
                link_events+=w.link_slot!=0;replaced+=w.replaced;
                const auto* obj=o.object(o.find_object(w.target.object));require(obj!=nullptr,"16 target WHO");
                if(prior_who){++adjacent;same_who+=prior_who==w.target.object;same_type+=prior_type==obj->type;}
                prior_who=w.target.object;prior_type=obj->type;
            }
            std::uint64_t direct_sources=0,path_sources=0,empty_paths=0;
            for(const auto& link:o.explicit_links()){
                if(link.source.member.is_member())++direct_sources;
                else if(link.source.member.is_path()){++path_sources;const auto* path=o.path(link.source.member.payload());require(path!=nullptr,"16 source path");empty_paths+=path->steps.count==0;}
                else throw std::runtime_error("16 invalid source endpoint");
            }
            std::unordered_set<std::uint32_t> source_roots;
            for(auto id:f.c.sources())source_roots.insert(id.value());
            std::uint64_t source_contributions=0,source_dependencies=0,source_objects=0,adjacent_dependency_repeats=0;
            std::optional<header_contribution> previous;
            for(const auto& c:m->contributions){
                if(!source_roots.contains(c.root.value())){previous.reset();continue;}
                ++source_contributions;
                if(c.kind==header_contribution_kind::object)++source_objects;
                if(c.kind==header_contribution_kind::dependency){++source_dependencies;
                    if(previous&&previous->kind==c.kind&&previous->who==c.who&&previous->root==c.root&&previous->location.file==c.location.file)++adjacent_dependency_repeats;
                }
                previous=c;
            }
            std::cout<<"SOURCE16_SHAPE direct_targets="<<direct_targets<<" path_targets="<<path_targets<<" link_events="<<link_events<<" replaced="<<replaced
                <<" adjacent="<<adjacent<<" adjacent_same_who="<<same_who<<" adjacent_same_type="<<same_type
                <<" direct_sources="<<direct_sources<<" path_sources="<<path_sources<<" whole_object_sources="<<empty_paths
                <<" source_contributions="<<source_contributions<<" source_dependencies="<<source_dependencies
                <<" source_object_contributions="<<source_objects<<" adjacent_dependency_repeats="<<adjacent_dependency_repeats<<'\n';
        }
        m.reset(); // Single Current Project, destruction excluded from samples.
    }
    std::cout<<"SOURCE16_PHASES_PASS rounds="<<rounds<<'\n';
}

// Exact ordered event stream; no normalization, deduplication or padding bytes.
void source17_events(const fs::path& manifest){
    frontend f(manifest,8);std::unique_ptr<header_compilation> m;
    require_stage(compile_project_semantics(f.c,f.p,f.f,op,f.d,m),f.d,"17 events");
    require(m&&!f.d.has_errors(),"17 complete G");
    auto loc=[](header_location l){std::cout<<' '<<l.file.value()<<' '<<l.range.offset<<' '<<l.range.length;};
    for(const auto& c:m->contributions){std::cout<<"C "<<c.who.value()<<' '<<c.root.value()<<' '<<unsigned(c.kind);loc(c.location);std::cout<<'\n';}
    for(const auto& w:m->source_writes){std::cout<<"S "<<w.target.object.value()<<' '<<w.target.member.value()<<' '<<w.root.value()<<' '<<w.link_slot<<' '<<unsigned(w.replaced);loc(w.location);std::cout<<'\n';}
    for(const auto& w:m->source_warnings){std::cout<<"W "<<unsigned(w.binding);loc(w.location);std::cout<<'\n';}
    std::cout<<"SOURCE17_EVENTS_PASS "<<m->contributions.size()<<' '<<m->source_writes.size()<<' '<<m->source_warnings.size()<<'\n';
}

// Diagnostic-only canonical constructor values. The original construction
// program is untouched. A byte-array op is expanded ONLY in the oracle.
namespace audit20 {
inline std::string byte_value(unsigned char b){
    const auto bits=b>=128?static_cast<std::uint64_t>(static_cast<std::int64_t>(b)-256):static_cast<std::uint64_t>(b);
    return std::to_string(b>=128?1:2)+"\t"+std::to_string(bits)+"\t0";
}
inline std::string element(std::string_view path,std::uint64_t i){return std::string(path)+"["+std::to_string(i)+"]";}
// Last write wins for the same exact owner-local path; insertion order of
// distinct, nonoverlapping scalar cells is not observable at this boundary.
using values=std::map<std::string,std::string>;
inline void write_bytes(values& dst,std::string_view path,std::span<const std::uint8_t> data){
    for(std::size_t i=0;i<data.size();++i)dst.insert_or_assign(element(path,i),byte_value(data[i]));
}
inline void masked_bytes(values& dst,std::string_view path,std::string_view data,std::string_view mask,std::uint64_t extent){
    if(!extent||data.size()>extent||mask.size()>(extent+7)/8)throw std::runtime_error("invalid V4 byte array descriptor");
    if(!mask.empty()&&extent%8&&mask.size()==(extent+7)/8&&(static_cast<unsigned char>(mask.back())>> (extent%8)))throw std::runtime_error("V4 byte mask beyond extent");
    for(std::uint64_t i=0;i<extent;++i){if(!mask.empty()&&(i/8>=mask.size()||!(static_cast<unsigned char>(mask[static_cast<std::size_t>(i/8)])&(1u<<(i%8)))))continue;
        const auto byte=i<data.size()?static_cast<unsigned char>(data[static_cast<std::size_t>(i)]):static_cast<unsigned char>(0);
        dst.insert_or_assign(element(path,i),byte_value(byte));}
}
}

// This is appended to the test executable only. The 15B compiler is unchanged.
void source20a_full(const fs::path& manifest){
    frontend f(manifest,8);std::unique_ptr<header_compilation> m;project_semantic_profile p;
    const auto status=compile_project_semantics(f.c,f.p,f.f,op,f.d,m,&p);
    if(!succeeded(status)){
        require(status==server_status::project_configuration_invalid&&!m&&f.d.records().size()==1&&f.d.has_errors(),"unexpected V5 failure/partial candidate");
        const auto& error=f.d.records()[0];std::cout<<"REJECT\t"<<error.id.value()<<'\t'<<audit15c::hex(audit15c::path_name(error.location.file))<<'\t'<<error.location.offset<<'\t'<<error.location.length<<'\t'<<audit15c::escaped(error.detail)<<'\n';return;
    }
    require(m&&!f.d.has_errors(),"20A no candidate");
    const auto file_path=[&](std::uint32_t id){const auto* file=f.c.find(file_id{id});require(file!=nullptr,"audit file id");return audit15c::path_name(file->path);};
    audit15c::names names(m->identities,m->strings,file_path);audit15c::output out;
    const auto& types=m->types;const auto& objects=m->objects;
    std::unordered_map<std::uint32_t,semantic_type_ref> type_refs;
    auto remember=[&](semantic_type_ref t){require(bool(t),"invalid audit type");type_refs.emplace(t.value(),t);return t.value();};
    const auto named=[](semantic_type_ref t){return t.kind()==semantic_type_kind::named?identity_ref::from_raw(0x80000000u|t.payload()):identity_ref{};};
    auto value=[&](semantic_value v){if(v.kind==semantic_value_kind::byte_array)return std::string("8\t")+audit15c::hex(v.low?m->strings.spelling(v.low):std::string_view{})+":"+audit15c::hex(v.high?m->strings.spelling(v.high):std::string_view{})+"\t"+std::to_string(v.operand);return std::to_string(static_cast<unsigned>(v.kind))+"\t"+std::to_string(v.bits())+"\t"+(v.kind==semantic_value_kind::object_binding?names.get(identity_ref::from_raw(v.operand)):std::to_string(v.operand));};
    auto path_text=[&](semantic_type_ref root,semantic_endpoint_ref e){
        std::vector<semantic_step> steps;require(bool(e),"invalid endpoint");
        if(e.is_member())steps.push_back({e.payload(),semantic_step_kind::member,{}});
        else if(e.is_pair()){steps.push_back(e.pair_step(0));steps.push_back(e.pair_step(1));}
        else{require(e.is_path(),"invalid endpoint kind");const auto* pth=objects.path(e.payload());require(pth&&pth->root==root,"endpoint root differs");steps=objects.steps(e.payload());semantic_type_ref leaf;require(objects.resolve_path(root,steps,leaf)&&leaf==pth->value,"endpoint leaf differs");}
        if(!e.is_path()){semantic_type_ref leaf;require(objects.resolve_path(root,steps,leaf),"invalid inline endpoint path");}
        std::string result;for(const auto& s:steps)result+=audit15c::step(static_cast<unsigned>(s.kind),s.value);return result;
    };
    const auto type_shape=[&](auto&& self,semantic_type_ref type,unsigned depth)->std::string{
        require(depth<128,"audit type depth");if(type.kind()==semantic_type_kind::intrinsic)return "i"+std::to_string(type.payload());if(type.kind()==semantic_type_kind::named)return "n"+names.get(named(type));const auto* d=types.derived(type);require(d!=nullptr,"invalid audit derived type");return "d"+std::to_string(static_cast<unsigned>(d->kind))+":"+std::to_string(d->extent)+"("+self(self,d->child,depth+1)+")";
    };
    // Precompute only diagnostic names and local shapes; no instance expansion in G.
    auto ep=[&](semantic_endpoint e){const auto* o=objects.object(objects.find_object(e.object));require(o!=nullptr&&!e.member.is_pair(),"invalid canonical object endpoint");return path_text(o->type,e.member);};
    auto emit=[&](const std::string& target,const std::string& tp,const std::string& source,const std::string& sp){out.row('L',target,tp,source,sp);};
    std::vector<std::unordered_set<std::string>> overrides(objects.object_count()+1);
    for(const auto& link:objects.explicit_links()){
        auto target=ep(link.target);const auto slot=objects.find_object(link.target.object);require(slot&&overrides[slot].insert(target).second,"duplicate explicit target");emit(names.get(link.target.object),target,names.get(link.source.object),ep(link.source));
    }
    const auto load=[&](std::uint32_t raw){
        const auto t=type_refs.at(raw);audit15c::plan result;
        if(const auto* d=types.derived(t)){
            if(d->kind==semantic_derived_kind::bounded_array)result.children.push_back({remember(d->child),2,0,d->extent});
            else if(d->kind==semantic_derived_kind::const_qualified||d->kind==semantic_derived_kind::volatile_qualified)result.children.push_back({remember(d->child),0,0,1});
        }else if(const auto id=named(t);id){
            for(const auto& r:m->binding_program(id)){
                auto sr=t;std::string absolute;if(r.static_referent){const auto* o=objects.object(objects.find_object(r.static_referent));require(o!=nullptr,"missing static referent");sr=o->type;absolute=names.get(o->who);}
                result.rules.push_back({path_text(t,r.target_path),path_text(sr,r.referent_path),std::move(absolute)});
            }
            std::uint64_t i=0;for(const auto& b:types.bases(id))result.children.push_back({remember(types.named(b.who)),3,i++,1});
            i=0;for(const auto& field:types.members(id))result.children.push_back({remember(field.type),1,i++,1});
        }return result;
    };
    audit15c::expander expand(load);std::size_t internal_writes=0;
    for(std::uint32_t slot=1;slot<=objects.object_count();++slot){const auto* obj=objects.object(slot);require(obj!=nullptr,"object slot missing");const bool internal=(obj->state&semantic_objects::internal_static)!=0;
        out.row('O',names.get(obj->who),type_shape(type_shape,obj->type,0),unsigned(internal),unsigned((obj->state&semantic_objects::explicit_initial)!=0),value(objects.construction(slot)));
        // V4 applies Header relative programs only to objects created in Source roots.
        if(!internal){auto claimed=std::move(overrides[slot]);expand.object(remember(obj->type),names.get(obj->who),claimed,emit);}
    }
    for(const auto& w:objects.initializations()){
        const auto* obj=objects.object(objects.find_object(w.target.object));require(obj!=nullptr,"initialization object missing");
        if(obj->state&semantic_objects::internal_static){++internal_writes;out.row('K',names.get(w.target.object),ep(w.target),value(w.value));continue;}
        out.row('I',names.get(w.target.object),ep(w.target),value(w.value));
    }
    // Ordinal endpoint comparison requires identical Type/member/base shapes.
    for(std::uint32_t i=1;i<=m->identities.size();++i){
        const auto id=m->identities.at_slot(i);if(id.kind()!=identity_kind::type)continue;const auto* type=types.find(id);if(!type)continue;
        const auto& owner=names.get(id);out.row('T',owner,static_cast<unsigned>(type->kind),static_cast<unsigned>(type->record_kind),unsigned(type->defined),unsigned(type->polymorphic),static_cast<unsigned>(type->storage),unsigned(type->enum_flags),type->index_member);
        std::uint32_t j=0;for(const auto& b:types.bases(id))out.row('B',owner,j++,names.get(b.who),static_cast<unsigned>(b.access),unsigned(b.flags));
        j=0;for(const auto& field:types.members(id)){
            const auto origin=std::uint32_t(field.origin[0])|(std::uint32_t(field.origin[1])<<8)|(std::uint32_t(field.origin[2])<<16);
            out.row('M',owner,j,audit15c::escaped(m->strings.get(field.name)),type_shape(type_shape,field.type,0),static_cast<unsigned>(field.access),origin);
            const auto v=types.construction(id,j);if(v.kind==semantic_value_kind::member_binding||v.kind==semantic_value_kind::object_binding)out.row('D',owner,j,value(v));++j;
        }
    }
    // Type-local default for EVERY member (including zero, enums, aliases
    // and reference bindings). Do not infer defaults from object instances.
    for(std::uint32_t i=1;i<=m->identities.size();++i){
        const auto id=m->identities.at_slot(i);if(id.kind()!=identity_kind::type||!types.find(id))continue;
        std::uint32_t j=0;for(const auto& field:types.members(id)){
            (void)field;const auto v=types.construction(id,j);
            require(v.kind!=semantic_value_kind::byte_array&&v.kind!=semantic_value_kind::byte_patch,"unexpected packed direct V5 member default");
            out.row('V',names.get(id),j++,value(v));
        }
    }
    std::uint64_t constructor_records=0,expanded_cells=0;
    for(const auto& item:m->path_programs){
        const auto id=identity_ref::from_raw(item.first);audit20::values cells;
        for(const auto& instruction:item.second){
            ++constructor_records;
            const auto* descriptor=objects.path(instruction.path);semantic_type_ref leaf;
            require(descriptor&&descriptor->root==types.named(id)&&objects.resolve_path(descriptor->root,objects.steps(instruction.path),leaf)&&descriptor->value==leaf,"20A constructor path invalid");
            const auto path=audit15c::escaped(constructor_path(*m,id,instruction.path));
            require(!path.empty(),"20A empty constructor path");
            if(instruction.value.kind==semantic_value_kind::byte_array){
                const auto bytes=m->copy_bytes(instruction);const auto* array=types.derived(leaf);
                require(!bytes.empty()&&bytes.size()==instruction.value.operand&&array&&array->kind==semantic_derived_kind::bounded_array&&array->child==types.intrinsic(semantic_intrinsic::char_type)&&bytes.size()<=array->extent,"20A invalid byte program");
                audit20::write_bytes(cells,path,bytes);
            }else{
                require(instruction.value.kind!=semantic_value_kind::byte_patch,"unexpected V5 constructor patch encoding");
                cells.insert_or_assign(path,value(instruction.value));
            }
        }
        for(const auto& [path,v]:cells){out.row('C',names.get(id),path,v);++expanded_cells;}
    }
    std::cerr<<"V5_CONSTRUCTION20_METRICS program_records="<<constructor_records<<" constructor_cells="<<expanded_cells<<" internal_writes="<<internal_writes<<'\n';

    const auto sources=f.c.sources();std::unordered_set<std::uint32_t> source_ids;for(auto id:sources)source_ids.insert(id.value());
    auto source_file=[&](file_id id){return source_ids.contains(id.value());};
    for(const auto& c:m->contributions)if(c.kind==header_contribution_kind::object&&source_file(c.root))out.row('P',names.get(c.who),audit15c::hex(file_path(c.location.file.value())));
    for(const auto& e:m->source_writes){if(e.link_slot){const auto links=objects.explicit_links();require(e.link_slot<=links.size()&&links[e.link_slot-1].target==e.target,"source link provenance slot");out.row('R',names.get(e.target.object),ep(e.target),audit15c::hex(file_path(e.location.file.value())));}else out.row('P',names.get(e.target.object),audit15c::hex(file_path(e.location.file.value())));}
    std::uint32_t n=0;for(const auto& d:f.d.records()){require(d.id.value()==2034,"unexpected Source warning");out.row('W',++n,audit15c::hex(audit15c::path_name(d.location.file)),d.location.offset,d.location.length,audit15c::escaped(d.detail));}
    n=0;for(auto id:f.c.headers())out.root('H',++n,file_path(id.value()),f.c.snapshot(id));n=0;for(auto id:sources)out.root('S',++n,file_path(id.value()),f.c.snapshot(id));
    std::cerr<<"V5_FULL_AUDIT_METRICS header_ms="<<p.header_ms<<" source_ms="<<p.source_ms<<" objects="<<objects.object_count()<<" explicit_links="<<objects.explicit_links().size()<<" expanded_relative_links="<<expand.emitted()<<" initializations="<<objects.initializations().size()<<" internal_writes_excluded="<<internal_writes<<'\n';out.finish();
}

// Diagnostic fixture: compile with the same output owner across success,
// failure, and retry. No previous Project survives a rejected candidate.
void source20a2_lifecycle(const fs::path& manifest){
    const auto dir=manifest.parent_path();std::unique_ptr<header_compilation> m;
    auto compile=[&](bool success){frontend f(manifest,2);const auto result=compile_project_semantics(f.c,f.p,f.f,op,f.d,m);
        if(success){require_stage(result,f.d,"20A2 lifecycle success");require(m&&!f.d.has_errors(),"20A2 candidate expected");}
        else require(!succeeded(result)&&!m&&f.d.has_errors()&&f.d.records().size()==1&&f.d.records()[0].id.value()==2025,"20A2 failed candidate must be destroyed");};
    put(dir/"A.page","extern char Text[16]; Text[9]=65; Text[2]=0;\n");put(dir/"B.page","char Text[16]; Text[9]=66;\n");compile(true);
    require(m->objects.pending_extern_count()==0&&m->objects.object_count()==1&&m->objects.initializations().size()==1&&m->source_writes.size()==3&&m->source_warnings.size()==1,"20A2 initial result");
    const auto v=m->objects.initializations()[0].value;
    require(v.kind==semantic_value_kind::byte_array&&v.operand==16&&m->strings.spelling(v.low)==std::string(9,'\0')+"B"&&m->strings.spelling(v.high)==std::string("\x04\x02",2),"20A2 expected partial bytes/mask");
    put(dir/"B.page","char Text[16]; Text=\"1234567890123456\";\n");compile(false);
    put(dir/"A.page","char Replacement[4]; Replacement=\"x\";\n");put(dir/"B.page","");compile(true);
    require(m->objects.object_count()==1&&m->objects.initializations().size()==1&&!m->identities.find(m->identities.root(),m->strings.find("Text"),identity_kind::object),"20A2 retry must not retain old WHO");
    const auto full=m->objects.initializations()[0].value;require(full.kind==semantic_value_kind::byte_array&&full.operand==4&&full.high==0&&m->strings.spelling(full.low)=="x","20A2 full write encoding");
    put(dir/"B.page","extern int Missing;\n");compile(false);
    put(dir/"A.page","int Final=7;\n");put(dir/"B.page","");compile(true);
    require(m->objects.object_count()==1&&m->objects.initializations().empty()&&m->objects.pending_extern_count()==0,"20A2 fresh final retry");
    std::cout<<"SOURCE20A2_SINGLE_CURRENT_PASS failures=2 retries=2 stable_array=1\n";
}

// Diagnostic only. Each pointer slot is explicitly enumerated from the ABI layout.
// No mask for non-pointer bytes. Native addresses normalize to region WHO + offset.
namespace physical_audit20b2 {
using U=std::uint64_t;
struct region {std::string name,shape;U offset,size,alignment;std::vector<U> pointers;};
inline void need(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
inline void emit(std::span<const std::byte> image,std::vector<region> regions){
    std::sort(regions.begin(),regions.end(),[](const auto& a,const auto& b){return a.offset<b.offset;});
    U end=0;std::unordered_set<std::string> names;
    for(auto& r:regions){need(r.size&&r.offset>=end&&r.offset<=image.size()&&r.size<=image.size()-r.offset&&names.insert(r.name).second,"physical region overlap or duplicate");end=r.offset+r.size;std::sort(r.pointers.begin(),r.pointers.end());}
    const auto base=reinterpret_cast<std::uintptr_t>(image.data());
    auto target=[&](U p){if(!p)return std::string("null");need(p>=base&&p-base<image.size(),"non-native or unresolved pointer");const U off=p-base;auto it=std::upper_bound(regions.begin(),regions.end(),off,[](U x,const region& r){return x<r.offset;});need(it!=regions.begin(),"pointer outside logical regions");--it;need(off-it->offset<it->size,"pointer into padding between logical regions");return it->name+"+"+std::to_string(off-it->offset);};
    audit15c::output out;
    for(const auto& r:regions){out.row('A',r.name,r.shape,r.size,r.alignment);U cursor=0;for(U p:r.pointers){need(p>=cursor&&p<=r.size&&8<=r.size-p,"invalid/overlapping pointer slot");if(p>cursor)out.row('B',r.name,cursor,audit15c::hex(std::string_view(reinterpret_cast<const char*>(image.data()+r.offset+cursor),static_cast<std::size_t>(p-cursor))));U ptr=0;std::memcpy(&ptr,image.data()+r.offset+p,8);out.row('P',r.name,p,target(ptr));cursor=p+8;}if(cursor<r.size)out.row('B',r.name,cursor,audit15c::hex(std::string_view(reinterpret_cast<const char*>(image.data()+r.offset+cursor),static_cast<std::size_t>(r.size-cursor))));}
    out.finish();
}
}

// Adapter executed only by the contract executable, never by the server.
void physical20b_fixture(const fs::path& manifest){
    using namespace physical20b;
    frontend f(manifest,8);std::unique_ptr<header_compilation> m;project_semantic_profile profile;
    require_stage(compile_project_semantics(f.c,f.p,f.f,op,f.d,m,&profile),f.d,"20B fixture semantic compilation");require(m!=nullptr&&!f.d.has_errors(),"20B candidate");
    const auto start=std::chrono::steady_clock::now();compiler c(*m);const auto p=c.compile();const auto compiled=std::chrono::steady_clock::now();
    std::vector<std::byte> image(static_cast<std::size_t>(p.bytes));p.execute(image);const auto executed=std::chrono::steady_clock::now();
    const auto get_who=[&](std::string_view name,identity_kind k){const auto id=m->identities.find(m->identities.root(),m->strings.find(name),k);require(bool(id),"20B fixture WHO");return id;};
    layout_compiler lc(m->types);const auto block=m->types.named(get_who("Block",identity_kind::type));const auto leaf=m->types.named(get_who("Leaf",identity_kind::type));const auto base=m->types.named(get_who("Base",identity_kind::type));
    struct NativeBase {int base=7;};struct NativeLeaf {int value=3;char text[8]="abc";};
    struct NativeBlock:NativeBase{NativeLeaf item;NativeLeaf a[2];int out=11;int& local=out;int& nested;int* ptr=nullptr;int& shared;const char* label="hello";NativeBlock(int& s,int* n=nullptr):nested(n?*n:item.value),shared(s){a[1].value=13;item.text[1]=90;}};
    // Native pointer mirror only locates reference slots. Independently verify
    // the reference representation in the actual reference-containing class.
    struct NativeShape:NativeBase{NativeLeaf item;NativeLeaf a[2];int out;int* local;int* nested;int* ptr;int* shared;const char* label;};
    NativeShape shape{};int shared=5;NativeBlock nb(shared);NativeBlock na(shared,&nb.item.value);na.ptr=&nb.out;nb.out=77;na.item.text[3]=88;std::memset(na.a[0].text,0,8);std::memcpy(na.a[0].text,"xy",2);
    const auto off=[](const auto& obj,const auto& member){return U(reinterpret_cast<std::uintptr_t>(&member)-reinterpret_cast<std::uintptr_t>(&obj));};
    const auto& bl=lc.get(block);const auto& ll=lc.get(leaf);const auto& ba=lc.get(base);
    require(bl.size==sizeof(NativeBlock)&&bl.alignment==alignof(NativeBlock)&&sizeof(NativeShape)==sizeof(NativeBlock)&&alignof(NativeShape)==alignof(NativeBlock),"native block size/alignment");
    require(ll.size==sizeof(NativeLeaf)&&ll.alignment==alignof(NativeLeaf)&&ba.size==sizeof(NativeBase)&&ba.alignment==alignof(NativeBase),"native child layout");
    require(bl.bases==std::vector<U>{off(shape,static_cast<NativeBase&>(shape))},"native base offset");
    require(bl.members==std::vector<U>{off(shape,shape.item),off(shape,shape.a),off(shape,shape.out),off(shape,shape.local),off(shape,shape.nested),off(shape,shape.ptr),off(shape,shape.shared),off(shape,shape.label)},"native field offsets");
    require(ll.members==std::vector<U>{off(nb.item,nb.item.value),off(nb.item,nb.item.text)}&&ba.members==std::vector<U>{off(nb,nb.base)-off(nb,static_cast<NativeBase&>(nb))},"native scalar offsets");
    const auto native_slot=[](const NativeBlock& n,U o){std::uintptr_t a=0;std::memcpy(&a,reinterpret_cast<const std::byte*>(&n)+o,8);return a;};
    for(const auto* n:{&na,&nb}){require(native_slot(*n,bl.members[3])==reinterpret_cast<std::uintptr_t>(&n->local)&&native_slot(*n,bl.members[4])==reinterpret_cast<std::uintptr_t>(&n->nested)&&native_slot(*n,bl.members[6])==reinterpret_cast<std::uintptr_t>(&n->shared),"native reference slot encoding");}
    const auto obj_offset=[&](std::string_view name){const auto slot=m->objects.find_object(get_who(name,identity_kind::object));require(slot&&slot<=p.objects.size(),"fixture placement");return p.objects[slot-1].offset;};
    const auto a=obj_offset("A"),b=obj_offset("B");U shared_offset=0;bool found_shared=false;
    for(std::uint32_t i=1;i<=m->objects.object_count();++i){const auto* o=m->objects.object(i);if(o->type==m->types.intrinsic(I::signed_int)&&(o->state&semantic_objects::internal_static)){require(!found_shared,"ambiguous Shared fixture");found_shared=true;shared_offset=p.objects[i-1].offset;}}
    require(found_shared,"missing Shared fixture");const auto addr=[&](U o){require(o<image.size(),"address out of range");return reinterpret_cast<std::uintptr_t>(image.data()+o);};
    const auto read_ptr=[&](U o){require(o<=image.size()&&8<=image.size()-o,"pointer read range");std::uintptr_t x=0;std::memcpy(&x,image.data()+o,8);return x;};
    const auto same=[&](U o,const void* data,std::size_t n){require(o<=image.size()&&n<=image.size()-o&&std::memcmp(image.data()+o,data,n)==0,"native value mismatch");};
    same(shared_offset,&shared,sizeof(shared));std::uint64_t blocks=0;
    for(std::uint32_t i=1;i<=m->objects.object_count();++i){const auto* o=m->objects.object(i);if(o->type!=block)continue;const U q=p.objects[i-1].offset;NativeBlock normal(shared);const NativeBlock& n=q==a?na:q==b?nb:normal;++blocks;
        same(q+bl.bases[0]+ba.members[0],&n.base,sizeof(int));same(q+bl.members[0]+ll.members[0],&n.item.value,sizeof(int));same(q+bl.members[0]+ll.members[1],n.item.text,8);
        for(U j=0;j<2;++j){same(q+bl.members[1]+j*ll.size+ll.members[0],&n.a[j].value,sizeof(int));same(q+bl.members[1]+j*ll.size+ll.members[1],n.a[j].text,8);}
        same(q+bl.members[2],&n.out,sizeof(int));require(read_ptr(q+bl.members[3])==addr(q+bl.members[2]),"local reference");require(read_ptr(q+bl.members[4])==addr((q==a?b:q)+bl.members[0]+ll.members[0]),"relative or explicit reference");require(read_ptr(q+bl.members[5])==(q==a?addr(b+bl.members[2]):0),"explicit pointer");require(read_ptr(q+bl.members[6])==addr(shared_offset),"static reference");const auto label=read_ptr(q+bl.members[7]);const auto image_base=reinterpret_cast<std::uintptr_t>(image.data());require(label>=image_base&&label-image_base<=image.size()&&6<=image.size()-(label-image_base),"literal pointer range");same(label-image_base,"hello",6);
    }
    // Reinitialize after mutation: same plan, same buffer, exact initial state.
    const auto before=image;std::fill(image.begin(),image.end(),std::byte{0xA5});p.execute(image);require(image==before,"fresh execute differs after mutation");
    require(blocks>=2&&p.links.size()==2,"fixture coverage");std::cout<<"PHYSICAL20B_FIXTURE_PASS blocks="<<blocks<<" recipes="<<p.recipes.size()<<" recipe_ops="<<p.recipe_operations()<<" graph_descriptors="<<p.graph.size()<<" canonical_roots="<<p.canonical_roots.size()<<" explicit_links="<<p.links.size()<<" patches="<<p.patches.size()<<" bytes="<<p.bytes<<" compile_ms="<<std::chrono::duration<double,std::milli>(compiled-start).count()<<" execute_ms="<<std::chrono::duration<double,std::milli>(executed-compiled).count()<<'\n';
}
void physical20b_census(const fs::path& manifest){
    frontend f(manifest,8);std::unique_ptr<header_compilation> m;project_semantic_profile p;require_stage(compile_project_semantics(f.c,f.p,f.f,op,f.d,m,&p),f.d,"20B census semantic compile");require(m!=nullptr&&!f.d.has_errors(),"20B census candidate");
    using namespace physical20b;layout_compiler lc(m->types);std::map<std::string,std::uint64_t> rejected;U size=0,objects=0,types=0,failed_types=0;const auto start=std::chrono::steady_clock::now();
    for(std::uint32_t i=1;i<=m->identities.size();++i){const auto id=m->identities.at_slot(i);if(id.kind()!=identity_kind::type)continue;const auto* t=m->types.find(id);if(!t||!t->defined)continue;try{(void)lc.get(m->types.named(id));++types;}catch(const unsupported& e){++failed_types;++rejected[std::string("type: ")+e.what()];}}
    for(std::uint32_t i=1;i<=m->objects.object_count();++i){const auto* o=m->objects.object(i);require(o!=nullptr,"census object missing");try{const auto& l=lc.get(o->type);size=add(align(size,l.alignment),l.size);++objects;}catch(const unsupported& e){++rejected[std::string("object: ")+e.what()];}}
    const auto end=std::chrono::steady_clock::now();
    const auto root_line=[&](char kind,std::uint32_t ordinal,file_id id){const auto* file=f.c.find(id);require(file!=nullptr,"census root file");const auto data=f.c.snapshot(id);std::cout<<"F\t"<<kind<<'\t'<<ordinal<<'\t'<<audit15c::hex(audit15c::path_name(file->path))<<'\t'<<data.size()<<'\t'<<audit15c::fingerprint(data)<<'\n';};
    std::uint32_t ordinal=0;for(auto id:f.c.headers())root_line('H',++ordinal,id);ordinal=0;for(auto id:f.c.sources())root_line('S',++ordinal,id);
    for(const auto& [why,n]:rejected)std::cout<<"UNSUPPORTED "<<n<<' '<<why<<'\n';
    std::cout<<"PHYSICAL20B_LAYOUT_CENSUS types="<<types<<" failed_types="<<failed_types<<" objects="<<objects<<" failed_objects="<<m->objects.object_count()-objects<<" layout_slots="<<lc.count()<<" object_bytes="<<size<<" explicit_links="<<m->objects.explicit_links().size()<<" layout_ms="<<std::chrono::duration<double,std::milli>(end-start).count()<<'\n';
}
void physical20b_reject(const fs::path& manifest){frontend f(manifest,8);std::unique_ptr<header_compilation> m;require_stage(compile_project_semantics(f.c,f.p,f.f,op,f.d,m),f.d,"20B negative semantic compile");require(m!=nullptr,"20B negative candidate");try{physical20b::compiler c(*m);auto p=c.compile();std::vector<std::byte> image(static_cast<std::size_t>(p.bytes));p.execute(image);}catch(const physical20b::unsupported& e){std::cout<<"PHYSICAL20B_REJECT "<<e.what()<<'\n';return;}throw std::runtime_error("unsupported physical candidate accepted");}

void physical20b2_oracle(const fs::path& manifest,bool layout_only=false){
    using namespace physical20b;using physical_audit20b2::region;
    frontend f(manifest,8);std::unique_ptr<header_compilation> m;require_stage(compile_project_semantics(f.c,f.p,f.f,op,f.d,m),f.d,"20B2 semantic compile");require(m!=nullptr,"20B2 missing G");
    const auto file=[&](std::uint32_t n){const auto* f1=f.c.find(file_id{n});require(f1!=nullptr,"physical file");return audit15c::path_name(f1->path);};audit15c::names names(m->identities,m->strings,file);layout_compiler lc(m->types);
    const auto shape=[&](auto&& self,T type,unsigned depth)->std::string{require(depth<128,"V5 type depth");if(type.kind()==semantic_type_kind::intrinsic)return "i"+std::to_string(type.payload());if(type.kind()==semantic_type_kind::named)return "n"+names.get(named(type));auto* d=m->types.derived(type);require(d!=nullptr,"V5 derived type");return "d"+std::to_string(static_cast<unsigned>(d->kind))+":"+std::to_string(d->extent)+"("+self(self,d->child,depth+1)+")";};
    if(layout_only){
        audit15c::output out;std::unordered_set<std::uint32_t> seen;std::map<std::string,U> counts;
        auto visit=[&](auto&& self,T type,unsigned depth)->void{require(depth<128,"V5 layout audit depth");if(!seen.insert(type.value()).second)return;const auto& l=lc.get(type);const auto key=shape(shape,type,0);out.row('L',key,l.size,l.alignment);if(auto* d=m->types.derived(type)){if(d->kind!=D::pointer)self(self,d->child,depth+1);return;}if(auto id=named(type);id){auto* r=m->types.find(id);require(r!=nullptr,"V5 layout audit type");if(r->kind!=semantic_named_kind::record)return;std::size_t i=0;for(auto b:m->types.bases(id)){out.row('B',key,i,l.bases[i]);++i;self(self,m->types.named(b.who),depth+1);}i=0;for(auto field:m->types.members(id)){out.row('M',key,i,l.members[i]);++i;self(self,field.type,depth+1);}}};
        for(std::uint32_t i=1;i<=m->objects.object_count();++i){auto* o=m->objects.object(i);require(o!=nullptr,"V5 layout object");++counts[shape(shape,o->type,0)];visit(visit,o->type,0);}for(const auto& [key,count]:counts)out.row('O',key,count);
        std::uint32_t n=0;for(auto id:f.c.headers())out.root('H',++n,file(id.value()),f.c.snapshot(id));n=0;for(auto id:f.c.sources())out.root('S',++n,file(id.value()),f.c.snapshot(id));out.finish();return;
    }
    std::uint32_t root_n=0;for(auto id:f.c.headers()){auto data=f.c.snapshot(id);std::cerr<<"F\tH\t"<<++root_n<<'\t'<<audit15c::hex(file(id.value()))<<'\t'<<data.size()<<'\t'<<audit15c::fingerprint(data)<<'\n';}root_n=0;for(auto id:f.c.sources()){auto data=f.c.snapshot(id);std::cerr<<"F\tS\t"<<++root_n<<'\t'<<audit15c::hex(file(id.value()))<<'\t'<<data.size()<<'\t'<<audit15c::fingerprint(data)<<'\n';}
    const auto started=std::chrono::steady_clock::now();compiler c(*m);const auto p=c.compile();const auto compiled=std::chrono::steady_clock::now();check(p.bytes<=2ull*1024*1024*1024,"research image exceeds 2 GiB cap");std::vector<std::byte> image(static_cast<std::size_t>(p.bytes));execution_metrics metrics;p.execute(image,&metrics);const auto executed=std::chrono::steady_clock::now();const auto static_graph_roots=std::count_if(p.objects.begin(),p.objects.end(),[&](const placement& o){return !o.graph_enabled&&(p.recipes.at(o.recipe).phases&4);});std::cerr<<"PHYSICAL20B3_ORACLE_V5 bytes="<<p.bytes<<" compile_ms="<<std::chrono::duration<double,std::milli>(compiled-started).count()<<" allocation_execute_ms="<<std::chrono::duration<double,std::milli>(executed-compiled).count()<<" static_graph_roots="<<static_graph_roots<<" deferred_instances="<<metrics.deferred_instances<<" early_resolutions="<<metrics.early_resolutions<<" duplicate_dynamic_selectors="<<metrics.duplicate_dynamic_selectors<<'\n';
    auto pointers=[&](auto&& self,T type,U offset,std::vector<U>& out,unsigned depth)->void{require(depth<128,"V5 pointer slot depth");if(auto* d=m->types.derived(type)){if(d->kind==D::pointer||ref(d->kind)){out.push_back(offset);return;}if(cv(d->kind)){self(self,d->child,offset,out,depth+1);return;}require(d->kind==D::bounded_array,"V5 unsupported array");auto stride=lc.get(d->child).size;for(U i=0;i<d->extent;++i)self(self,d->child,offset+i*stride,out,depth+1);return;}if(auto id=named(type);id){const auto* r=m->types.find(id);require(r!=nullptr,"V5 ABI record");if(r->kind!=semantic_named_kind::record)return;auto& l=lc.get(type);std::size_t i=0;for(auto b:m->types.bases(id))self(self,m->types.named(b.who),offset+l.bases[i++],out,depth+1);i=0;for(auto field:m->types.members(id))self(self,field.type,offset+l.members[i++],out,depth+1);}};
    std::vector<region> regions;auto add_region=[&](std::string who,T type,U offset){auto& l=lc.get(type);region r{std::move(who),shape(shape,type,0),offset,l.size,l.alignment,{}};pointers(pointers,type,0,r.pointers,0);regions.push_back(std::move(r));};
    for(std::uint32_t i=1;i<=m->objects.object_count();++i){auto* o=m->objects.object(i);require(o!=nullptr,"physical object");add_region(names.get(o->who),o->type,p.objects[i-1].offset);}
    const auto canonical=c.canonical_type_order();require(canonical.size()==p.canonical_roots.size(),"canonical region catalog");for(std::size_t i=0;i<canonical.size();++i)add_region("@canonical:"+shape(shape,canonical[i],0),canonical[i],p.canonical_roots[i].offset);
    physical_audit20b2::emit(image,std::move(regions));
}
// Census examines each type-owned rule once and every explicit link/initialization.
// No expansion to instance links. Full compile/execute attempted only on supported slice.
void physical20b2_dependencies(const fs::path& manifest){
    using namespace physical20b;frontend f(manifest,8);std::unique_ptr<header_compilation> m;require_stage(compile_project_semantics(f.c,f.p,f.f,op,f.d,m),f.d,"20B2 real semantics");require(m!=nullptr,"20B2 missing G");
    layout_compiler lc(m->types);std::uint64_t rules=0,rule_dynamic_targets=0,rule_dynamic_sources=0,rule_final_refs=0,explicit_dynamic_targets=0,explicit_dynamic_sources=0,explicit_final_refs=0,dynamic_initializations=0,failed_rules=0,failed_links=0,failed_initializations=0;std::map<std::string,std::uint64_t> failures;
    auto is_ref=[&](T t){auto* d=m->types.derived(unqual(m->types,t));return d&&ref(d->kind);};
    auto object=[&](identity_ref id){auto* o=m->objects.object(m->objects.find_object(id));require(o!=nullptr,"census object WHO");return o->type;};
    for(std::uint32_t i=1;i<=m->identities.size();++i){auto id=m->identities.at_slot(i);if(id.kind()!=identity_kind::type)continue;for(const auto& b:m->binding_program(id)){++rules;try{auto root=m->types.named(id);auto target=lower(*m,lc,root,b.target_path);auto source=lower(*m,lc,b.static_referent?object(b.static_referent):root,b.referent_path);rule_dynamic_targets+=!target.address.dereferences.empty();rule_dynamic_sources+=!source.address.dereferences.empty();rule_final_refs+=is_ref(source.type);}catch(const unsupported& e){++failed_rules;++failures[e.what()];}}}
    for(const auto& b:m->objects.explicit_links()){try{auto target=lower(*m,lc,object(b.target.object),b.target.member);auto source=lower(*m,lc,object(b.source.object),b.source.member);explicit_dynamic_targets+=!target.address.dereferences.empty();explicit_dynamic_sources+=!source.address.dereferences.empty();explicit_final_refs+=is_ref(source.type);}catch(const unsupported& e){++failed_links;++failures[e.what()];}}
    for(const auto& w:m->objects.initializations()){try{dynamic_initializations+=!lower(*m,lc,object(w.target.object),w.target.member).address.dereferences.empty();}catch(const unsupported& e){++failed_initializations;++failures[e.what()];}}
    auto root_line=[&](char kind,std::uint32_t ordinal,file_id id){const auto* file=f.c.find(id);require(file!=nullptr,"dependency root file");const auto data=f.c.snapshot(id);std::cout<<"F\t"<<kind<<'\t'<<ordinal<<'\t'<<audit15c::hex(audit15c::path_name(file->path))<<'\t'<<data.size()<<'\t'<<audit15c::fingerprint(data)<<'\n';};
    std::uint32_t ordinal=0;for(auto id:f.c.headers())root_line('H',++ordinal,id);ordinal=0;for(auto id:f.c.sources())root_line('S',++ordinal,id);
    for(const auto& [reason,n]:failures)std::cout<<"LOWER_FAILURE "<<n<<' '<<reason<<'\n';
    std::cout<<"PHYSICAL20B2_DEPENDENCIES rules="<<rules<<" rule_dynamic_targets="<<rule_dynamic_targets<<" rule_dynamic_sources="<<rule_dynamic_sources<<" rule_final_refs="<<rule_final_refs<<" explicit_links="<<m->objects.explicit_links().size()<<" explicit_dynamic_targets="<<explicit_dynamic_targets<<" explicit_dynamic_sources="<<explicit_dynamic_sources<<" explicit_final_refs="<<explicit_final_refs<<" dynamic_initializations="<<dynamic_initializations<<" failed_rules="<<failed_rules<<" failed_links="<<failed_links<<" failed_initializations="<<failed_initializations<<'\n';
    try{const auto start=std::chrono::steady_clock::now();compiler c(*m);const auto p=c.compile();const auto built=std::chrono::steady_clock::now();std::cout<<"PHYSICAL20B2_PLAN bytes="<<p.bytes<<" recipes="<<p.recipes.size()<<" recipe_ops="<<p.recipe_operations()<<" descriptors="<<p.graph.size()<<" explicit_links="<<p.links.size()<<" canonical_roots="<<p.canonical_roots.size()<<" dynamic_descriptors="<<p.dynamic_targets.size()<<" compile_ms="<<std::chrono::duration<double,std::milli>(built-start).count()<<'\n';
        // Cap is a research safety limit, not a semantic limit. Never publish an unverified image.
        check(p.bytes<=2ull*1024*1024*1024,"research image exceeds 2 GiB cap");std::vector<std::byte> image(static_cast<std::size_t>(p.bytes));const auto exec_start=std::chrono::steady_clock::now();execution_metrics metrics;p.execute(image,&metrics);const auto end=std::chrono::steady_clock::now();std::cout<<"PHYSICAL20B2_REAL_EXECUTED execute_ms="<<std::chrono::duration<double,std::milli>(end-exec_start).count()<<" deferred_instances="<<metrics.deferred_instances<<" early_resolutions="<<metrics.early_resolutions<<" duplicate_dynamic_selectors="<<metrics.duplicate_dynamic_selectors<<'\n';
    }catch(const unsupported& e){std::cout<<"PHYSICAL20B2_REAL_BLOCKER "<<e.what()<<'\n';}
}

void physical20b4_bindings(const fs::path& manifest){
    using namespace physical20b;
    const auto mode=manifest.parent_path().filename().string();
    frontend f(manifest,8);std::unique_ptr<header_compilation> m;require_stage(compile_project_semantics(f.c,f.p,f.f,op,f.d,m),f.d,"20B4 semantic");require(m&&!f.d.has_errors(),"20B4 candidate");
    compiler build(*m,true);const auto p=build.compile();std::vector<std::byte> image(static_cast<std::size_t>(p.bytes));binding_trace trace;execution_metrics met;
    p.execute(image,&met,&trace);const auto before=image;const auto warnings=collect_binding_warnings(*m,p,trace);
    // Only after image is complete: diagnostics cannot mutate the image.
    diagnostic_collection post;emit_binding_warnings(f.c,warnings,op,post);require(!post.has_errors()&&post.records().size()==2*warnings.size(),"post warning/note count");require(image==before,"diagnostics modified native image");
    p.execute(image);require(image==before,"diagnostics OFF changed physical state");
    compiler no_diagnostics(*m);const auto other=no_diagnostics.compile();other.execute(image);require(image==before,"diagnostic provenance changes execution");
    auto who=[&](std::string_view name){auto id=m->identities.find(m->identities.root(),m->strings.find(name),identity_kind::object);require(bool(id),"20B4 object WHO missing");return id;};
    layout_compiler lc(m->types);auto offset=[&](std::string_view name,std::uint32_t member){auto slot=m->objects.find_object(who(name));require(slot&&slot<=p.objects.size(),"20B4 object slot");const auto& l=lc.get(m->objects.object(slot)->type);require(member<l.members.size(),"20B4 member slot");return p.objects[slot-1].offset+l.members[member];};
    auto object=[&](std::string_view name){return p.objects[m->objects.find_object(who(name))-1].offset;};
    auto address=[&](U o){return reinterpret_cast<U>(image.data()+o);};auto word=[&](U o){U x=0;std::memcpy(&x,image.data()+o,8);return x;};
    require(word(offset("Target",1))==address(offset("Winner",0)),"wrong binding winner");
    if(mode=="early-overwrite"){require(word(offset("A",0))==address(object("Other")),"early slot winner");require(word(offset("Other",1))==address(offset("Other",0)),"captured target moved");require(word(offset("Observer",1))==address(offset("Other",0)),"source dependency not resolved to final winner");}
    const auto logical=std::count_if(warnings.begin(),warnings.end(),[](const auto& w){return w.logical;});
    if(mode=="independent")require(warnings.empty(),"unexpected independent warning");
    else if(mode=="nested-tree"||mode=="same-root"){
        require(logical==1&&warnings.size()==1,"logical warning count");const auto& w=warnings.front();require(w.winner.source.object==who("Winner")&&w.loser.source.object==who("Loser"),"superseded source provenance");
        if(mode=="nested-tree")require(w.winner.root!=w.loser.root&&w.winner.event<w.loser.event,"nested fixture did not reverse registration order");
    }else if(mode=="interleaved-rebind")require(logical==1&&warnings.size()>=2,"logical and physical conflict missing");
    else require(!warnings.empty()&&logical==0,"physical conflict warning missing");
    // Contextual preparation with different worker counts must produce the
    // same effective image and conflict counts; this is a test-only second G.
    frontend single(manifest,1);std::unique_ptr<header_compilation> one;require_stage(compile_project_semantics(single.c,single.p,single.f,op,single.d,one),single.d,"20B4 one worker semantic");require(one&&!single.d.has_errors(),"one worker candidate");compiler single_build(*one,true);const auto single_plan=single_build.compile();require(single_plan.bytes==p.bytes,"worker layout differs");binding_trace single_trace;single_plan.execute(image,nullptr,&single_trace);require(image==before,"worker scheduling changed image");const auto single_warnings=collect_binding_warnings(*one,single_plan,single_trace);require(single_warnings.size()==warnings.size(),"worker warning count differs");
    for(std::size_t i=0;i<warnings.size();++i){const auto& a=warnings[i];const auto& b=single_warnings[i];require(a.logical==b.logical&&a.physical_slot==b.physical_slot&&a.winner.root==b.winner.root&&a.loser.root==b.loser.root&&a.winner.location.range.offset==b.winner.location.range.offset&&a.loser.location.range.offset==b.loser.location.range.offset,"worker diagnostic order differs");}
    for(const auto& w:warnings)std::cout<<"BINDING_WARNING logical="<<w.logical<<" slot="<<w.physical_slot<<" winner_root="<<w.winner.root.value()<<" winner_file="<<w.winner.location.file.value()<<" winner_offset="<<w.winner.location.range.offset<<" winner_event="<<w.winner.event<<" winner_instance="<<w.winner.instance.value()<<" loser_root="<<w.loser.root.value()<<" loser_file="<<w.loser.location.file.value()<<" loser_offset="<<w.loser.location.range.offset<<" loser_event="<<w.loser.event<<" loser_instance="<<w.loser.instance.value()<<'\n';
    std::cout<<"PHYSICAL20B4_BINDINGS_PASS warnings="<<warnings.size()<<" logical="<<logical<<" deferred="<<met.deferred_instances<<" early="<<met.early_resolutions<<" diagnostics_equal=1\n";
}

// Full project diagnostics ON/OFF gate. This runs separately from the timed
// V4/V5 memory oracle, so the normal pipeline metrics remain comparable.
void physical20b4_full_diagnostics(const fs::path& manifest){
    using namespace physical20b;
    frontend f(manifest,8);std::unique_ptr<header_compilation> m;require_stage(compile_project_semantics(f.c,f.p,f.f,op,f.d,m),f.d,"20B4 full diagnostic semantic");require(m&&!f.d.has_errors(),"20B4 full diagnostic candidate");
    using clock=std::chrono::steady_clock;
    compiler build(*m,true);const auto p=build.compile();std::vector<std::byte> image(static_cast<std::size_t>(p.bytes));
    const auto start=clock::now();p.execute(image);const auto off=clock::now();const auto before=image;
    binding_trace trace;const auto start_on=clock::now();p.execute(image,nullptr,&trace);const auto on=clock::now();require(image==before,"FULL diagnostic journal changed physical image");
    const auto cold=clock::now();const auto warnings=collect_binding_warnings(*m,p,trace);const auto end=clock::now();require(image==before,"FULL diagnostic collector changed image");
    std::cout<<"PHYSICAL20B4_FULL_DIAGNOSTICS_PASS objects="<<p.objects.size()<<" bytes="<<image.size()<<" provenance="<<p.provenance.size()<<" conflict_events="<<trace.conflicts.size()<<" warnings="<<warnings.size()<<" off_ms="<<std::chrono::duration<double,std::milli>(off-start).count()<<" on_ms="<<std::chrono::duration<double,std::milli>(on-start_on).count()<<" post_ms="<<std::chrono::duration<double,std::milli>(end-cold).count()<<" diagnostics_equal=1\n";
}

void physical20b5_classify(const fs::path& manifest){
    using namespace physical20b;
    frontend f(manifest,8);std::unique_ptr<header_compilation> m;require_stage(compile_project_semantics(f.c,f.p,f.f,op,f.d,m),f.d,"20B5 semantic");require(m&&!f.d.has_errors(),"20B5 candidate");
    using clock=std::chrono::steady_clock;
    compiler build(*m,true);const auto p=build.compile();std::vector<std::byte> image(static_cast<std::size_t>(p.bytes));
    p.execute(image);const auto before=image;binding_trace trace;p.execute(image,nullptr,&trace);require(image==before,"20B5 trace changed image");
    const auto start=clock::now();const auto raw=collect_binding_warnings(*m,p,trace);const auto classes=classify_warnings(*m,p,raw);const auto end=clock::now();
    require(image==before,"20B5 classification changed image");
    // Full machine-readable ledger. Native offsets, not process addresses.
    for(std::size_t i=0;i<f.c.files().size();++i){const auto path=f.c.files()[i].path.generic_u8string();std::cout<<"FILE "<<i+1<<' '<<std::quoted(std::string(reinterpret_cast<const char*>(path.data()),path.size()))<<'\n';}
    const auto tree=f.c.tree();for(std::size_t i=0;i<tree.size();++i){const auto& n=tree[i];std::cout<<"TREE "<<i<<' '<<n.parent<<' '<<n.document.value()<<' '<<n.file.value()<<' '<<std::quoted(n.name)<<'\n';}
    auto site=[](const binding_site& s){std::cout<<' '<<s.root.value()<<' '<<s.location.file.value()<<' '<<s.location.range.offset<<' '<<s.location.range.length<<' '<<s.event<<' '<<s.instance.value()<<' '<<s.owner.value()<<' '<<s.ordinal<<' '<<s.target.object.value()<<' '<<s.target.member.value()<<' '<<s.source.object.value()<<' '<<s.source.member.value();};
    for(std::size_t i=0;i<raw.size();++i){const auto& w=raw[i];const auto& c=classes.records[i];std::cout<<"CONFLICT "<<i<<' '<<binding_class_name(c.category)<<' '<<binding_is_warning(c.category)<<' '<<w.logical<<' '<<w.physical_slot<<' '<<w.early_overwrite<<' '<<c.referent_known<<' '<<c.loser_referent<<' '<<c.winner_referent;site(w.loser);site(w.winner);std::cout<<' '<<w.loser_occurrence.origin<<' '<<w.loser_occurrence.descriptor<<' '<<w.winner_occurrence.origin<<' '<<w.winner_occurrence.descriptor<<'\n';}
    // Actual Diagnostic API qualification for small cases; full run produces the
    // complete machine-readable ledger without copying large source snapshots.
    std::size_t emitted=0;
    if(p.objects.size()<10000){diagnostic_collection post;emit_classified_binding_warnings(f.c,raw,classes,op,post);require(!post.has_errors()&&post.records().size()==2*classes.warnings,"20B5 diagnostic count");emitted=post.records().size();}
    require(image==before,"20B5 emission changed image");
    std::cout<<"PHYSICAL20B5_CLASSIFICATION_PASS objects="<<p.objects.size()<<" bytes="<<image.size()<<" conflict_events="<<trace.conflicts.size()<<" raw="<<raw.size()<<" warnings="<<classes.warnings<<" unknown_referents="<<classes.unknown_referents<<" emitted="<<emitted<<" diagnostics_equal=1 post_ms="<<std::chrono::duration<double,std::milli>(end-start).count();
    for(std::size_t i=0;i<classes.counts.size();++i)std::cout<<' '<<binding_class_name(static_cast<binding_class>(i))<<'='<<classes.counts[i];std::cout<<'\n';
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
int main(int argc,char** argv){try{if(argc==1)contract();else if(argc==2)compile(path(argv[1]));else if(argc==3&&std::string_view(argv[1])=="--audit")compile(path(argv[2]),true);else if(argc==3&&std::string_view(argv[1])=="--audit-shared")compile(path(argv[2]),true,semantic_program_mode::selective);else if(argc==3&&std::string_view(argv[1])=="--profile")real_project(path(argv[2]),semantic_program_mode::direct,true);else if(argc==3&&std::string_view(argv[1])=="--profile-shared")real_project(path(argv[2]),semantic_program_mode::selective,true);else if(argc==3&&std::string_view(argv[1])=="--project-shared")real_project(path(argv[2]),semantic_program_mode::selective);else if(argc==3&&std::string_view(argv[1])=="--census")structural_census(path(argv[2]));else if(argc==3&&std::string_view(argv[1])=="--cpu-loop")cpu_loop(path(argv[2]));else if(argc==3&&std::string_view(argv[1])=="--cpu-phases")cpu_phases(path(argv[2]));else if(argc==3&&std::string_view(argv[1])=="--header-input")header_input(path(argv[2]));else if(argc==3&&std::string_view(argv[1])=="--prepare-only")prepare_only(path(argv[2]));else if(argc==3&&std::string_view(argv[1])=="--project")real_project(path(argv[2]));else if(argc==3&&std::string_view(argv[1])=="--source-audit")source15_audit(path(argv[2]));else if(argc==3&&std::string_view(argv[1])=="--source-project")source15_project(path(argv[2]));else if(argc==3&&std::string_view(argv[1])=="--source-contract")source15_contract(path(argv[2]));else if(argc==3&&std::string_view(argv[1])=="--source-context-contract")source_context_contract(path(argv[2]));else if(argc==3&&std::string_view(argv[1])=="--source15b-audit")source15b_audit(path(argv[2]));else if(argc==3&&std::string_view(argv[1])=="--source15b-structural")source15b_structural(path(argv[2]));else if(argc==3&&std::string_view(argv[1])=="--source15b-project")source15b_project(path(argv[2]));else if(argc==3&&std::string_view(argv[1])=="--source15c-full")source15c_full(path(argv[2]));else if(argc==3&&std::string_view(argv[1])=="--source20a-full")source20a_full(path(argv[2]));else if(argc==3&&std::string_view(argv[1])=="--source20a2-lifecycle")source20a2_lifecycle(path(argv[2]));else if(argc==3&&std::string_view(argv[1])=="--physical20b-fixture")physical20b_fixture(path(argv[2]));else if(argc==3&&std::string_view(argv[1])=="--physical20b-census")physical20b_census(path(argv[2]));else if(argc==3&&std::string_view(argv[1])=="--physical20b-reject")physical20b_reject(path(argv[2]));else if(argc==3&&std::string_view(argv[1])=="--physical20b2-oracle")physical20b2_oracle(path(argv[2]));else if(argc==3&&std::string_view(argv[1])=="--physical20b2-layout")physical20b2_oracle(path(argv[2]),true);else if(argc==3&&std::string_view(argv[1])=="--physical20b4-bindings")physical20b4_bindings(path(argv[2]));else if(argc==3&&std::string_view(argv[1])=="--physical20b4-full-diagnostics")physical20b4_full_diagnostics(path(argv[2]));else if(argc==3&&std::string_view(argv[1])=="--physical20b5-classify")physical20b5_classify(path(argv[2]));else if(argc==3&&std::string_view(argv[1])=="--physical20b2-dependencies")physical20b2_dependencies(path(argv[2]));else if(argc==3&&std::string_view(argv[1])=="--source16-phases")source16_phases(path(argv[2]),8);else if(argc==3&&std::string_view(argv[1])=="--source17-events")source17_events(path(argv[2]));else if(argc==3&&std::string_view(argv[1])=="--source-header-phase")source_header_phase(path(argv[2]));else if(argc==3&&std::string_view(argv[1])=="--unified-audit")source15_unified_audit(path(argv[2]));else throw std::runtime_error("args: [project.json] or --prepare-only project.json");return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
