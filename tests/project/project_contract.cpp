#include "project/project_configuration.hpp"
#include "project/file/source_snapshot.hpp"
#include "diagnostics/diagnostic_descriptor.hpp"
#include "diagnostics/diagnostic_formatter.hpp"
#include "filesystem_path.hpp"
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace {
using namespace cw::server;
constexpr operation_id op{73};
int checks = 0;
void check(bool value,const char* label) {
    ++checks;
    if(!value) throw std::runtime_error(label);
}
void put(const std::filesystem::path& path,std::string_view text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path,std::ios::binary|std::ios::trunc);
    out.write(text.data(),static_cast<std::streamsize>(text.size()));
    if(!out) throw std::runtime_error("fixture write failed");
}
std::string root(std::string_view items,std::string_view pp=R"({"predefines":[]})",std::string_view extra={}) {
    return "{\"version\":1,\"name\":\"Root\",\"project\":["+std::string(items)+"],\"preprocessor\":"+std::string(pp)+std::string(extra)+"}";
}
std::string item(std::string_view name,std::string_view type,std::string_view path) {
    return "{\"name\":\""+std::string(name)+"\",\"type\":\""+std::string(type)+"\",\"path\":\""+std::string(path)+"\"}";
}
std::string nested(std::string_view items) {return "{\"version\":1,\"name\":\"Nested\",\"project\":["+std::string(items)+"]}";}
void expect_failure(const std::filesystem::path& path,const std::string& text,const diagnostic_descriptor& descriptor,
    std::string_view detail={},bool location=false) {
    put(path,text);
    diagnostic_collection diagnostics;
    project_configuration cfg;
    check(compose_project_configuration(path,op,diagnostics,cfg)==server_status::project_configuration_invalid,"invalid project status");
    check(cfg.files().empty()&&cfg.tree().empty(),"no partial output");
    check(diagnostics.records().size()==1,"one diagnostic");
    const auto& record=diagnostics.records()[0];
    check(record.id==descriptor.id && record.operation==op && record.severity==descriptor.default_severity,"diagnostic contract");
    check(detail.empty()||record.detail==detail,"diagnostic detail");
    check(!location||record.location.has_position(),"diagnostic location");
}
int contract() {
    auto dir=std::filesystem::current_path()/"project-contract-fixture";
    if (!std::filesystem::create_directory(dir)) throw std::runtime_error("fixture directory exists; use a fresh CTest build");
    struct cleanup {std::filesystem::path path; ~cleanup(){std::error_code e;std::filesystem::remove_all(path,e);}} guard{dir};
    auto path=dir/"project.json";
    put(dir/"sub/project.json",nested(item("Nested H","header","../A.h")+","+item("Nested S","source","sub.page")));
    const auto group=std::string(R"({"name":"G","type":"group","children":[)")+item("A","header","A.h")+","+item("A again","header","./A.h")+"]}";
    const auto items=group+","+item("Sub","project","sub/project.json")+","+item("Root S","source","R.page")+","+item("Assign","assign","bindings.assign");
    const auto text=root(items,R"({"predefines":[{"name":"UNIT"},{"name":"PLC","replacement":"UNIT"}],"include_directories":["inc","../other"]})",R"(,"ic":"IC.json","tasks":"Tasks.json")");
    put(path,text);
    put(dir/"bindings.assign","  Target = Source  \r\n\n S2\tT2\nTarget=Source\n");
    put(dir/"Tasks.json",R"({"version":1,"auto_load":true,"tasks":[]})");
    diagnostic_collection diagnostics; project_configuration cfg;
    check(succeeded(compose_project_configuration(path,op,diagnostics,cfg)),"compose valid tree");
    check(diagnostics.empty(),"no diagnostics");
    check(cfg.files().size()==6,"unique files root=1, A=2, sub=3, R=4, assign=5, sub.page=6");
    check(cfg.headers().size()==1&&cfg.headers()[0]==file_id{2},"duplicate header physical dedup");
    check(cfg.sources().size()==2&&cfg.sources()[0]==file_id{4}&&cfg.sources()[1]==file_id{6},"immediate registration before recursion");
    check(cfg.assigns().size()==1&&cfg.assigns()[0]==file_id{5},"assign roots");
    check(cfg.edges().size()==6,"unique document-file edges");
    check(cfg.tree().size()==10,"all declaration nodes incl nested root and duplicate headers");
    check(cfg.tree()[0].name=="Root"&&cfg.tree()[0].parent==no_project_node&&cfg.tree()[0].file==file_id{1},"root tree node");
    check(cfg.tree()[1].name=="G"&&!cfg.tree()[1].file&&cfg.tree()[1].parent==0,"group tree node");
    check(cfg.tree()[2].parent==1&&cfg.tree()[3].parent==1&&cfg.tree()[2].file==cfg.tree()[3].file,"duplicate declaration occurrence");
    check(cfg.tree()[4].file==file_id{3}&&cfg.tree()[7].parent==4&&cfg.tree()[7].name=="Nested", "nested document root");
    check(cfg.tree()[8].document==file_id{3}&&cfg.tree()[8].file==file_id{2}&&cfg.tree()[9].file==file_id{6},"nested header/sources tree");
    check(cfg.preprocessor().predefines.size()==2&&cfg.preprocessor().predefines[1].replacement=="UNIT","predefines order");
    check(cfg.preprocessor().include_directories.size()==2&&cfg.preprocessor().include_directories[1]=="../other","include dirs order");
    check(cfg.preprocessor().root_directory==dir.lexically_normal(),"root base");
    check(cfg.runtime_locators().ic==std::filesystem::path{"IC.json"}&&cfg.runtime_locators().tasks==std::filesystem::path{"Tasks.json"},"runtime locators separate");
    check(cfg.runtime_locators().task_definitions.tasks.empty()&&!cfg.runtime_locators().task_definitions.auto_load,"no task load at composition");
    check(cfg.snapshot(file_id{1})==text&&!cfg.snapshot(file_id{3}).empty(),"configuration bytes owned");
    check(cfg.snapshot(file_id{2}).empty()&&cfg.snapshot(file_id{4}).empty()&&!cfg.assigns_prepared(),"no header/source/assign acquisition during composition");
    check(succeeded(prepare_project_assigns(cfg,op,diagnostics)),"prepare assigns");
    check(cfg.assigns_prepared()&&cfg.assign_records().size()==3,"assign records preserve repeats");
    check(cfg.assign_source(cfg.assign_records()[0])=="Source"&&cfg.assign_target(cfg.assign_records()[0])=="Target","equal assignment orientation");
    check(cfg.assign_source(cfg.assign_records()[1])=="S2"&&cfg.assign_target(cfg.assign_records()[1])=="T2","tab orientation");
    check(cfg.assign_source(cfg.assign_records()[2])=="Source"&&cfg.assign_target(cfg.assign_records()[2])=="Target","duplicate assign preserved");
    check(succeeded(prepare_project_assigns(cfg,op,diagnostics))&&cfg.assign_records().size()==3,"idempotent snapshot");
    const auto old=cfg.assign_source(cfg.assign_records()[0]);
    check(old.data()>=cfg.snapshot(file_id{5}).data()&&old.data()<cfg.snapshot(file_id{5}).data()+cfg.snapshot(file_id{5}).size(),"assign view aliases snapshot");
    project_runtime_configuration runtime;
    check(succeeded(load_project_runtime_configuration(path,op,diagnostics,runtime))&&runtime.task_definitions.auto_load,"separate runtime config parser");
    // Malformed construction leaves an existing successful result untouched.
    put(path,"{"); diagnostics.clear();
    check(!succeeded(compose_project_configuration(path,op,diagnostics,cfg))&&cfg.files().size()==6&&cfg.assign_records().size()==3,"transactional configuration replacement");
    check(diagnostics.records().size()==1&&diagnostics.records()[0].id==diagnostics::project_invalid_json.id,"JSON error diagnostic");
    expect_failure(path,R"({"name":"bad","version":1,"project":[],"preprocessor":{"predefines":[]}})",diagnostics::project_invalid_configuration,{},true);
    expect_failure(path,root(item("X","other","x")),diagnostics::project_invalid_configuration,{},true);
    expect_failure(path,root("",R"({"predefines":[{"name":"BAD","replacement":"42"}]})"),diagnostics::project_invalid_configuration,"predefine.replacement must be a valid identifier",true);
    expect_failure(path,root(item("S1","source","x.page")+","+item("S2","source","./x.page")),diagnostics::project_duplicate_construction_input,"Source file is declared more than once");
    expect_failure(path,root(item("A1","assign","a")+","+item("A2","assign","a")),diagnostics::project_duplicate_construction_input,"Assign file is declared more than once");
    expect_failure(path,root(item("H","header","x")+","+item("S","source","x")),diagnostics::project_duplicate_construction_input,"Physical Project input is used with conflicting file kinds");
    expect_failure(path,root(item("P","project","sub/project.json")+","+item("P2","project","sub/project.json")),diagnostics::project_duplicate_construction_input,"Project configuration is referenced more than once");
    expect_failure(path,root(item("Self","project","project.json")),diagnostics::project_configuration_cycle,"Recursive Project configuration reference forms a cycle");
    expect_failure(path,root(item("Missing","project","missing.json")),diagnostics::project_configuration_read_failed,"Project configuration file does not exist");
    put(dir/"sub/project.json",root(""));
    expect_failure(path,root(item("P","project","sub/project.json")),diagnostics::project_invalid_configuration,"preprocessor is allowed only in the root Project configuration",true);
    put(dir/"sub/project.json","{");
    expect_failure(path,root(item("Malformed","project","sub/project.json")+","+item("Missing","project","missing.json")),diagnostics::project_configuration_read_failed,"Project configuration file does not exist");
    for (unsigned i=1;i<=256;++i) put(dir/("depth"+std::to_string(i)+".json"),nested(i==256?std::string{}:item("Next","project","depth"+std::to_string(i+1)+".json")));
    expect_failure(path,root(item("Next","project","depth1.json")),diagnostics::project_configuration_depth_exceeded,"Project configuration nesting exceeds 256 levels");
    // Assign diagnostics are from the exact original source line (including leading spaces).
    put(path,root(item("Bad","assign","bad.assign")));
    put(dir/"bad.assign","ok=value\r\n  a=b=c\r\n");
    project_configuration bad; diagnostics.clear();
    check(succeeded(compose_project_configuration(path,op,diagnostics,bad)),"bad assign still composes");
    check(prepare_project_assigns(bad,op,diagnostics)==server_status::project_configuration_invalid,"invalid assign status");
    check(!bad.assigns_prepared()&&bad.assign_records().empty()&&bad.snapshot(file_id{2}).empty(),"no partial assign commit");
    check(diagnostics.records().size()==1,"assign diagnostic count");
    const auto& r=diagnostics.records()[0];
    check(r.id==diagnostics::project_assign_invalid.id&&r.operation==op&&r.location.offset==10&&r.location.length==7&&r.location.line==2&&r.location.column==1,"assign exact range");
    check(r.detail=="Assign line must contain exactly one '=' or one tab separator","assign exact detail");
    std::string bytes;
    check(read_source_snapshot(dir/"missing.source",bytes)==snapshot_result::missing&&bytes.empty(),"missing physical input");
    // LOAD-side runtime parser must not require valid construction schema.
    put(path,R"({"version":"ignored","project":{"invalid":"ignored"},"tasks":"Tasks.json"})");diagnostics.clear();
    check(succeeded(load_project_runtime_configuration(path,op,diagnostics,runtime))&&runtime.task_definitions.auto_load,"LOAD resource-only behavior");
    std::cout<<"PROJECT_CONFIGURATION_CONTRACT_PASS "<<checks<<" checks\n";
    return 0;
}

// Read-only real-project audit. No artifact creation, SHM, source compilation,
// process launch, or mutation of the original project directory.
int audit(const std::filesystem::path& path,bool runtime_check) {
    diagnostic_collection diagnostics;project_configuration cfg;
    const auto start=std::chrono::steady_clock::now();
    auto status=compose_project_configuration(path,op,diagnostics,cfg);
    const auto composed=std::chrono::steady_clock::now();
    if(succeeded(status))status=prepare_project_assigns(cfg,op,diagnostics);
    const auto assigned=std::chrono::steady_clock::now();
    project_runtime_configuration runtime;
    if(succeeded(status)&&runtime_check)status=load_project_runtime_configuration(path,op,diagnostics,runtime);
    if(!succeeded(status)){format_diagnostics(std::cerr,diagnostics);std::cerr<<"PROJECT_CONFIGURATION_AUDIT_FAILED status="<<static_cast<int>(status)<<'\n';return 1;}
    std::uint64_t hash=14695981039346656037ull;
    const auto add=[&](std::string_view s){for(unsigned char c:s){hash^=c;hash*=1099511628211ull;}hash^=0xff;hash*=1099511628211ull;};
    const auto number=[&](std::uint64_t n){add(std::to_string(n));};
    std::size_t projects=0,groups=0,snapshot_bytes=0,acquired=0;
    for(std::size_t i=0;i<cfg.files().size();++i){const auto& f=cfg.files()[i];std::string utf8;if(filesystem_path_to_utf8(f.path,utf8)!=filesystem_path_result::success)return 2;add(utf8);number(static_cast<unsigned>(f.kind));if(f.kind==file_kind::project)++projects;if(f.snapshot_slot!=no_project_node){++acquired;auto s=cfg.snapshot(file_id{static_cast<std::uint32_t>(i+1)});snapshot_bytes+=s.size();add(s);}}
    for(const auto& n:cfg.tree()){number(n.parent);number(n.document.value());number(n.file.value());number(static_cast<unsigned>(n.path_type));add(n.name);if(!n.file)++groups;}
    for(const auto& e:cfg.edges()){number(e.from.value());number(e.to.value());}
    for (auto id : cfg.headers()) number(id.value());
    for (auto id : cfg.sources()) number(id.value());
    for (auto id : cfg.assigns()) number(id.value());
    for(const auto& p:cfg.preprocessor().predefines){add(p.name);add(p.replacement);}for(const auto& p:cfg.preprocessor().include_directories)add(p);
    for(const auto& r:cfg.assign_records()){number(r.file.value());add(cfg.assign_source(r));add(cfg.assign_target(r));}
    const auto ms=[](auto d){return std::chrono::duration<double,std::milli>(d).count();};
    std::cout<<"PROJECT_CONFIGURATION_AUDIT_PASS files="<<cfg.files().size()<<" projects="<<projects<<" headers="<<cfg.headers().size()<<" sources="<<cfg.sources().size()<<" assigns="<<cfg.assigns().size()<<" tree_nodes="<<cfg.tree().size()<<" groups="<<groups<<" edges="<<cfg.edges().size()<<" predefines="<<cfg.preprocessor().predefines.size()<<" include_dirs="<<cfg.preprocessor().include_directories.size()<<" assign_records="<<cfg.assign_records().size()<<" snapshots="<<acquired<<" snapshot_bytes="<<snapshot_bytes<<" tasks_locator="<<!cfg.runtime_locators().tasks.empty()<<" ic_locator="<<!cfg.runtime_locators().ic.empty()<<" runtime_checked="<<runtime_check<<" task_count="<<runtime.task_definitions.tasks.size()<<" digest="<<std::hex<<hash<<std::dec<<" compose_ms="<<ms(composed-start)<<" assign_ms="<<ms(assigned-composed)<<'\n';
    return 0;
}
}
#if defined(_WIN32)
int wmain(int argc,wchar_t** argv) {
#else
int main(int argc,char** argv) {
#endif
    try {
        if(argc==1)return contract();
        if(argc==2||argc==3)return audit(std::filesystem::path{argv[1]},argc==3);
        return 2;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
