#include "project/semantic/header_source_slice.hpp"
#include "filesystem_path.hpp"
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <set>
#include <sstream>
#include <stdexcept>
#include <tuple>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#else
#include <sys/resource.h>
#endif
namespace {
using namespace cw::server;namespace fs=std::filesystem;
constexpr operation_id op{95};
std::uint64_t peak_rss(){
#if defined(_WIN32)
    PROCESS_MEMORY_COUNTERS counters{};counters.cb=sizeof(counters);
    if(!K32GetProcessMemoryInfo(GetCurrentProcess(),&counters,sizeof(counters)))return 0;
    return counters.PeakWorkingSetSize;
#else
    rusage usage{};if(getrusage(RUSAGE_SELF,&usage)!=0)return 0;
#if defined(__APPLE__)
    return static_cast<std::uint64_t>(usage.ru_maxrss);
#else
    return static_cast<std::uint64_t>(usage.ru_maxrss)*1024;
#endif
#endif
}
void require(bool b,const char* msg){if(!b)throw std::runtime_error(msg);}
fs::path path(const char* s){fs::path p;require(filesystem_path_from_utf8(s,p)==filesystem_path_result::success,"UTF8 path");return p;}
void put(const fs::path& p,std::string_view s){std::ofstream out(p,std::ios::binary);out.write(s.data(),static_cast<std::streamsize>(s.size()));require(static_cast<bool>(out),"write fixture");}
std::string name(const header_source_slice& m,identity_ref id){identity_record r;require(m.identities.record(id,r),"WHO record");return std::string(m.strings.get(r.name));}
std::string typename_at(const header_source_slice& m,std::uint32_t t){return name(m,m.types.at(t-1).who);}
std::string membername(const header_source_slice& m,std::uint32_t t){return std::string(m.strings.get(m.members.at(t-1).name));}
std::string objname(const header_source_slice& m,std::uint32_t t){return name(m,m.objects.at(t-1).who);}
std::string endpoint(const header_source_slice& m,std::uint32_t obj,std::uint32_t member){return objname(m,obj)+"."+membername(m,member);}
struct projection{std::vector<std::string> rows;template<class... T>void add(const T&... fields){std::ostringstream s;((s<<fields),...);rows.push_back(s.str());}std::string text(){std::sort(rows.begin(),rows.end());std::string s;for(const auto& x:rows){s+=x;s+='\n';}return s;}};
std::string project(const header_source_slice& m,bool v4_scope){projection p;for(const auto& t:m.types){auto n=name(m,t.who);p.add("T ",n," ",t.base?typename_at(m,t.base):"-");for(auto id:t.members){auto& a=m.members.at(id-1);p.add("M ",n,".",membername(m,id));if(!v4_scope)p.add("MT ",n,".",membername(m,id)," ",static_cast<unsigned>(a.scalar)," ",a.reference);}for(const auto& rule:t.program){if(m.members[rule.target-1].owner!=(&t-m.types.data()+1))continue;if(!rule.referent)p.add("D ",n,".",membername(m,rule.target)," ",rule.bits);else p.add("R ",n,".",membername(m,rule.target)," ",membername(m,rule.referent));}}
    for(const auto& o:m.objects)p.add("O ",name(m,o.who)," ",typename_at(m,o.type));
    auto expanded=expand_slice_operations(m);for(const auto& r:expanded){if(r.source_object)p.add("L ",endpoint(m,r.object,r.member)," ",endpoint(m,r.source_object,r.source_member));else p.add("V ",endpoint(m,r.object,r.member)," ",r.bits);if(!v4_scope)p.add("P ",endpoint(m,r.object,r.member)," ",r.where.file.value()," ",r.where.range.offset," ",r.where.range.length);}
    if(v4_scope){require(m.mode!=slice_mode::direct,"V4 projection requires structural arm");for(const auto& r:m.exceptions){if(!r.source_object)p.add("I ",endpoint(m,r.object,r.member)," ",r.bits);else p.add("X ",endpoint(m,r.object,r.member)," ",endpoint(m,r.source_object,r.source_member));}}else{for(std::uint32_t i=1;i<=m.identities.size();++i){auto id=m.identities.at_slot(i);identity_record r;require(m.identities.record(id,r),"identity projection");p.add("WHO ",id.value()," ",r.parent.value()," ",r.name.value());}}
    return p.text();}
struct fixture {project_configuration c;frontend_physical p;frontend_contextual f;diagnostic_collection d;double front_ms=0;
    fixture(const fs::path& manifest,unsigned workers){const auto start=std::chrono::steady_clock::now();require(succeeded(compose_project_configuration(manifest,op,d,c)),"compose");require(succeeded(prepare_frontend_physical(c,op,d,p,workers)),"physical");require(succeeded(prepare_frontend_contextual(c,p,op,d,f))&&d.empty(),"contextual");front_ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();}
    std::unique_ptr<header_source_slice> compile(slice_mode mode){std::unique_ptr<header_source_slice> m;auto status=compile_header_source_slice(c,p,f,op,d,mode,m);if(!succeeded(status)){for(const auto& e:d.records())std::cerr<<e.detail<<" at "<<e.location.offset<<'\n';throw std::runtime_error("slice compilation");}require(m&&d.empty(),"model published");return m;}
};
void manifest(const fs::path& dir){put(dir/"project.json",R"({"version":1,"name":"Root","project":[{"name":"Header","type":"header","path":"types.h"},{"name":"Source","type":"source","path":"objects.page"}],"preprocessor":{"predefines":[]}})");}
void contract(){auto dir=fs::current_path()/"header-source-slice-fixture";require(fs::create_directory(dir),"fixture exists");struct cleanup{fs::path p;~cleanup(){std::error_code e;fs::remove_all(p,e);}} guard{dir};manifest(dir);put(dir/"types.h","struct BASE { float OUT; }; struct TYPE : BASE { float LOCAL; float& IN = LOCAL; float VALUE = 10.0f; };\n");put(dir/"objects.page","TYPE A; TYPE B; TYPE C; B.IN = A.OUT; C.VALUE = 12.0;\n");fixture f(dir/"project.json",4);auto a=f.compile(slice_mode::direct),b=f.compile(slice_mode::structural),c=f.compile(slice_mode::structural_reuse);require(project(*a,false)==project(*b,false)&&project(*a,false)==project(*c,false),"exact V5 arm projection");require(a->types.size()==2&&a->members.size()==4&&a->objects.size()==3&&a->dense.size()==6,"direct domain");require(b->dense.empty()&&b->exceptions.size()==2&&b->types[1].program.size()==2,"structural domain");require(c->metrics.type_lookups==2&&c->metrics.type_hits==2,"type resolution reuse");auto projection=project(*b,true);require(projection.find("L B.IN A.OUT\n")!=std::string::npos&&projection.find("L C.IN C.LOCAL\n")!=std::string::npos,"resolved inherited endpoint");require(projection.find("I C.VALUE 4622945017495814144\n")!=std::string::npos,"explicit value bits");require(projection.find("R TYPE.IN LOCAL\n")!=std::string::npos&&projection.find("X B.IN A.OUT\n")!=std::string::npos&&projection.find("X C.IN C.LOCAL\n")==std::string::npos&&projection.find("L B.IN B.LOCAL\n")==std::string::npos&&projection.find("V C.VALUE 4622945017495814144\n")!=std::string::npos,"separate raw and effective rules");
    for(const auto* source:{"MISSING A;","TYPE A; TYPE A;","TYPE A; A.IN = A.IN;","TYPE A; A.VALUE = 10.0; A.VALUE = 12.0;","TYPE A; A.NOPE = 1.0;","TYPE A; A.VALUE = 1.0f;"}){put(dir/"objects.page",source);fixture bad(dir/"project.json",2);auto sentinel=std::make_unique<header_source_slice>(slice_mode::direct);auto ptr=sentinel.get();require(!succeeded(compile_header_source_slice(bad.c,bad.p,bad.f,op,bad.d,slice_mode::structural_reuse,sentinel)),"reject invalid or unsupported Source");require(sentinel.get()==ptr&&bad.d.records().size()==1&&bad.d.records()[0].id.value()==2025&&bad.d.records()[0].operation==op,"transactional diagnostic");}
    put(dir/"types.h","struct A : B { int x; }; struct B { int y; };\n");put(dir/"objects.page","A x;");fixture bad(dir/"project.json",1);std::unique_ptr<header_source_slice> out;require(!succeeded(compile_header_source_slice(bad.c,bad.p,bad.f,op,bad.d,slice_mode::structural,out))&&!out&&bad.d.records().size()==1,"Header dependency ordering");std::cout<<"HEADER_SOURCE_SLICE_CONTRACT_PASS\n";}
void reject_case(const fs::path& manifest_path,unsigned workers,std::string_view detail){
    fixture f(manifest_path,workers);
    for(auto mode:{slice_mode::direct,slice_mode::structural,slice_mode::structural_reuse}){
        auto sentinel=std::make_unique<header_source_slice>(mode);auto* before=sentinel.get();
        diagnostic_collection d;auto status=compile_header_source_slice(f.c,f.p,f.f,op,d,mode,sentinel);
        require(status==server_status::project_configuration_invalid&&sentinel.get()==before,"reject invalid input without publication");
        require(d.records().size()==1&&d.records()[0].id.value()==2025&&d.records()[0].detail==detail,"expected diagnostic");
        std::cout<<d.records()[0].detail<<'\n';
    }
}
void bench(const fs::path& manifest_path,slice_mode mode,unsigned workers,const fs::path& stats,const fs::path& oracle){fixture f(manifest_path,workers);auto started=std::chrono::steady_clock::now();auto m=f.compile(mode);auto total=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();const auto& x=m->metrics;std::uint64_t rules=0,capacity=0;for(const auto& t:m->types){rules+=t.program.size();capacity+=t.program.capacity()*sizeof(slice_rule)+t.members.capacity()*sizeof(std::uint32_t);}capacity+=m->dense.capacity()*sizeof(slice_operation)+m->exceptions.capacity()*sizeof(slice_operation)+m->objects.capacity()*sizeof(slice_object)+m->members.capacity()*sizeof(slice_member)+m->types.capacity()*sizeof(slice_type)+m->strings.storage_bytes()+m->identities.storage_bytes();std::ofstream report(stats);report<<std::setprecision(12)<<"{\"frontend_ms\":"<<f.front_ms<<",\"header_ms\":"<<x.header_ms<<",\"source_ms\":"<<x.source_ms<<",\"compiler_ms\":"<<total<<",\"end_to_end_ms\":"<<f.front_ms+total<<",\"tokens\":"<<x.token_decodes<<",\"strings_interned\":"<<x.string_interns<<",\"type_lookups\":"<<x.type_lookups<<",\"type_hits\":"<<x.type_hits<<",\"member_lookups\":"<<x.member_lookups<<",\"member_hits\":"<<x.member_hits<<",\"types\":"<<m->types.size()<<",\"members\":"<<m->members.size()<<",\"objects\":"<<m->objects.size()<<",\"type_program_records\":"<<rules<<",\"dense_operations\":"<<m->dense.size()<<",\"exceptions\":"<<m->exceptions.size()<<",\"explicit_operations\":"<<x.explicit_operations<<",\"retained_capacity_bytes\":"<<capacity<<",\"peak_rss_before_audit_bytes\":"<<peak_rss()<<"}\n";report.close();require(static_cast<bool>(report),"metrics write");if(mode!=slice_mode::direct)put(oracle,project(*m,true));std::cout<<project(*m,false);}
}
int main(int argc,char** argv){try{if(argc==1)contract();else if(argc==4&&std::string_view(argv[1])=="--reject-inherited")reject_case(path(argv[2]),static_cast<unsigned>(std::stoul(argv[3])),"Reference binding names neither a member nor a visible Header static object");else if(argc==4&&std::string_view(argv[1])=="--reject-source-float")reject_case(path(argv[2]),static_cast<unsigned>(std::stoul(argv[3])),"Invalid floating literal");else if(argc==6){std::string_view mode=argv[2];require(mode=="direct"||mode=="structural"||mode=="reuse","mode");bench(path(argv[1]),mode=="direct"?slice_mode::direct:mode=="structural"?slice_mode::structural:slice_mode::structural_reuse,static_cast<unsigned>(std::stoul(argv[3])),path(argv[4]),path(argv[5]));}else throw std::runtime_error("args");return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
