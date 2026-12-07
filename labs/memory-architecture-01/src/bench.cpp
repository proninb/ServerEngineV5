#include "memory.hpp"
#include <iostream>
#include <iomanip>
using namespace v5mem;
struct ChildReport{double map,task;word faults,digest;};
int task_main(int argc,char** argv){
    require(argc==11,"task args");std::string name=argv[2];Layout l(bound(std::stoull(argv[3])),bound(std::stoull(argv[4])));const word expected=std::stoull(argv[5]),addr=std::stoull(argv[6]),value=std::stoull(argv[7]);const bool file=std::string_view(argv[8])!="-";Mapping anon;FileMapping backing;auto t=Clock::now();auto f0=fault_count();
#ifdef _WIN32
    (void)file;anon.attach(name,l.total,false);auto mem=anon.bytes();
#else
    if(file)backing.attach(argv[8],name,l.total);else anon.attach(name,l.total,false);auto mem=file?backing.bytes():anon.bytes();
#endif
    double map=elapsed(t);t=Clock::now();word digest=state_hash(mem);require(digest==expected,"task initial state digest");require(get(mem,l.chain)==addr&&addr>=base&&addr-base<l.total&&l.value_offset(static_cast<id>(addr-base)),"task pointer");word actual;auto* pointer=reinterpret_cast<void*>(static_cast<std::uintptr_t>(addr));std::memcpy(&actual,pointer,8);require(actual==value,"task value");word replacement=value^0xF00DFACEA5A55A5Aull;std::memcpy(pointer,&replacement,8);double task=elapsed(t);word f1=fault_count();require(f1>=f0,"task faults");std::ofstream f(argv[9],std::ios::binary|std::ios::trunc);f<<std::setprecision(17)<<map<<' '<<task<<' '<<f1-f0<<' '<<digest<<'\n';f.close();require(bool(f)&&std::string_view(argv[10])=="v1","task report");return 0;
}
struct Restore{double working_copy=0,map=0,materialize=0,task_wall=0,task_map=0,task_sweep=0,unload=0;word faults=0,task_faults=0;};
Restore restore(const std::string& exe,int arm,const Layout& l,const View& view,const std::vector<Partition>& ps,const Scratch& s,std::span<const std::byte> expected,word digest){
    Restore r;Mapping anon;FileMapping file;auto name=unique_name();auto master=s.path("initial.bin"),working=s.path("working.bin"),report=s.path("task.txt");require(!std::filesystem::exists(working)&&!std::filesystem::exists(report),"stale working state");word f0=fault_count();auto t=Clock::now();if(arm==3){require(std::filesystem::copy_file(master,working),"working copy");r.working_copy=elapsed(t);}t=Clock::now();if(arm==3)file.attach(working,name,l.total);else anon.attach(name,l.total,true);r.map=elapsed(t);auto mem=arm==3?file.bytes():anon.bytes();t=Clock::now();if(arm==0)execute(view,l,mem);else if(arm==1)parallel_execute(view,l,mem,ps);else if(arm==2)read_image(master,mem);r.materialize=elapsed(t);word f1=fault_count();require(f1>=f0,"restore faults");r.faults=f1-f0;
    // No parent read, verification or pretouch before the external task. A full
    // sweep is a deliberate readiness probe, not a claim about TASKMAIN latency.
    word addr=get(expected,l.chain),value=get(expected,static_cast<id>(addr-base));t=Clock::now();run_child(exe,{"--task",name,std::to_string(l.objects),std::to_string(l.slots-2),std::to_string(digest),std::to_string(addr),std::to_string(value),arm==3?working.string():"-",report.string(),"v1"});r.task_wall=elapsed(t);ChildReport cr{};std::ifstream input(report);require(bool(input>>cr.map>>cr.task>>cr.faults>>cr.digest)&&cr.digest==digest,"child report");input.close();require(std::filesystem::remove(report),"remove report");r.task_map=cr.map;r.task_sweep=cr.task;r.task_faults=cr.faults;
    const id off=static_cast<id>(addr-base);require(get(mem,off)==(value^0xF00DFACEA5A55A5Aull),"external mutation not shared");require(std::equal(mem.begin(),mem.begin()+off,expected.begin())&&std::equal(mem.begin()+off+8,mem.end(),expected.begin()+off+8),"full byte equivalence after mutation");
    // Do NOT restore the mutation. Next LOAD must recover the original state.
    t=Clock::now();anon.reset();file.reset();if(arm==3)require(std::filesystem::remove(working),"working cleanup");r.unload=elapsed(t);return r;
}
void output_restore(const char* prefix,const Restore& r){std::cout<<",\""<<prefix<<"copy_ms\":"<<r.working_copy<<",\""<<prefix<<"map_ms\":"<<r.map<<",\""<<prefix<<"materialize_ms\":"<<r.materialize<<",\""<<prefix<<"task_wall_ms\":"<<r.task_wall<<",\""<<prefix<<"task_map_ms\":"<<r.task_map<<",\""<<prefix<<"task_sweep_ms\":"<<r.task_sweep<<",\""<<prefix<<"unload_ms\":"<<r.unload<<",\""<<prefix<<"faults\":"<<r.faults<<",\""<<prefix<<"task_faults\":"<<r.task_faults;}
int main(int argc,char** argv){try{
    if(argc>1&&std::string_view(argv[1])=="--task")return task_main(argc,argv);
    const bool test=argc>1&&std::string_view(argv[1])=="--test";int rounds=test?0:argc>1?std::stoi(argv[1]):5;bool large=!test&&argc>2&&std::string_view(argv[2])=="large";unsigned workers=argc>3?static_cast<unsigned>(std::stoul(argv[3])):8;require(rounds>=0&&rounds<=30&&workers>=1&&workers<=32,"arguments");
    for(auto kind:{"unique","repeated","mixed","exceptions"}){
        id n=test?1024:large?30000:6000,w=large?400:64;Input in=fixture(kind,n,w);auto t=Clock::now();Prepared p(in);double prep=elapsed(t);t=Clock::now();Structural m(p,Structural::Mode::declarative);double semantic=elapsed(t);word logical_digest=scan_digest(m);
        auto native=large?native_probe<402>(n):native_probe<66>(n);auto expected=large?oracle<402>(in,native):oracle<66>(in,native);word digest=state_hash(expected);
        for(int round=0;round<=rounds;++round)for(int j=0;j<4;++j){int arm=(j+round)%4;const char* name=std::array{"serial_shm","parallel_shm","image_copy","mapped_working"}[arm];Scratch s;t=Clock::now();Layout l(n,w);double abi=elapsed(t);double compile_time,encode_time;Words b;{t=Clock::now();auto plan=compile(m,l,true);compile_time=elapsed(t);t=Clock::now();b=encode(plan,l);encode_time=elapsed(t);}t=Clock::now();auto view=open(b,l);double validate=elapsed(t);double partition_ms=0,image_build_ms=0,image_write_ms=0;word partition_bytes=0;std::vector<Partition> ps;
            if(arm==1){t=Clock::now();ps=partition(view,l,workers);partition_ms=elapsed(t);for(const auto& lane:ps)partition_bytes+=lane.direct.size()*8+lane.domains.size()*4+8;}
            if(arm>=2){t=Clock::now();std::vector<std::byte> image(l.total);execute(view,l,image);image_build_ms=elapsed(t);t=Clock::now();write_image(s.path("initial.bin"),image);image_write_ms=elapsed(t);require(image==expected,"producer initial image");}
            auto first=restore(argv[0],arm,l,view,ps,s,expected,digest);auto reload=restore(argv[0],arm,l,view,ps,s,expected,digest);
            if(arm>=2){std::vector<std::byte> check(l.total);read_image(s.path("initial.bin"),check);require(check==expected,"master image mutated");}
            std::cout<<std::setprecision(12)<<"{\"case\":\""<<kind<<"\",\"arm\":\""<<name<<"\",\"round\":"<<round<<",\"objects\":"<<n<<",\"links\":"<<m.size()<<",\"prep_ms\":"<<prep<<",\"semantic_ms\":"<<semantic<<",\"abi_ms\":"<<abi<<",\"compile_ms\":"<<compile_time<<",\"encode_ms\":"<<encode_time<<",\"validate_ms\":"<<validate<<",\"partition_ms\":"<<partition_ms<<",\"image_build_ms\":"<<image_build_ms<<",\"image_write_ms\":"<<image_write_ms<<",\"partition_bytes\":"<<partition_bytes<<",\"program_bytes\":"<<b.size()*8<<",\"image_bytes\":"<<(arm>=2?l.total:0)<<",\"working_bytes\":"<<(arm==3?l.total:0)<<",\"memory_bytes\":"<<l.total<<",\"lanes\":"<<(arm==1?ps.size():1)<<",\"page_size\":"<<page_size()<<",\"scan_digest\":\""<<logical_digest<<"\",\"state_digest\":\""<<digest<<"\",\"external_pass\":true,\"reload_pass\":true,\"master_pass\":true";output_restore("",first);output_restore("reload_",reload);std::cout<<"}\n"<<std::flush;
        }
    }
    if(test){Scratch s;std::array<std::byte,8> b{};write_image(s.path("bad.bin"),b);bool rejected=false;try{std::array<std::byte,16> v{};read_image(s.path("bad.bin"),v);}catch(const std::exception&){rejected=true;}require(rejected,"truncated image accepted");std::cout<<"MEMORY_CONTRACT_PASS 16 samples 32 native restores; truncated image rejected\n";}
    return 0;
}catch(const std::exception& e){std::cerr<<"MEMORY_ARCH_FAILED "<<e.what()<<'\n';return 1;}}
