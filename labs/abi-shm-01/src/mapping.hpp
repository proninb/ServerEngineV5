#pragma once
#include "abi.hpp"
#include <chrono>
#include <filesystem>
#include <thread>
#include <atomic>
#include <system_error>
#include <cerrno>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <psapi.h>
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/resource.h>
#include <signal.h>
#include <unistd.h>
#endif
namespace v5abi {
inline unsigned long process_id(){
#ifdef _WIN32
    return GetCurrentProcessId();
#else
    return static_cast<unsigned long>(getpid());
#endif
}
inline std::string unique_name(){static std::atomic<unsigned long> seq{0};return "V5AbiShm01_"+std::to_string(process_id())+"_"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+"_"+std::to_string(++seq);}
inline void valid_name(const std::string& n){require(!n.empty()&&n.size()<180&&n.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_")==std::string::npos,"mapping name");}
#ifdef _WIN32
inline std::wstring wide(const std::string& s){return std::wstring(s.begin(),s.end());} // ASCII protocol fields only
inline std::system_error os_error(const char* msg){return {static_cast<int>(GetLastError()),std::system_category(),msg};}
#else
inline std::system_error os_error(const char* msg){return {errno,std::generic_category(),msg};}
#endif
inline word fault_count(){
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS c{};c.cb=sizeof(c);if(!GetProcessMemoryInfo(GetCurrentProcess(),&c,sizeof(c)))throw os_error("GetProcessMemoryInfo");return c.PageFaultCount;
#else
    struct rusage r{};if(getrusage(RUSAGE_SELF,&r)!=0)throw os_error("getrusage");return static_cast<word>(r.ru_minflt)+static_cast<word>(r.ru_majflt);
#endif
}
class Mapping {
    std::byte* ptr=nullptr;std::size_t extent=0;
#ifdef _WIN32
    HANDLE handle=nullptr;
#else
    int fd=-1;bool owner=false;std::string os_name;
#endif
public:
    Mapping(const Mapping&)=delete;Mapping& operator=(const Mapping&)=delete;
    Mapping()=default;~Mapping(){reset();}
    void reset()noexcept{
#ifdef _WIN32
        if(ptr)UnmapViewOfFile(ptr);
        if(handle)CloseHandle(handle);
        handle=nullptr;
#else
        if(ptr)munmap(ptr,extent);
        if(fd>=0)close(fd);
        if(owner)shm_unlink(os_name.c_str());
        fd=-1;owner=false;os_name.clear();
#endif
        ptr=nullptr;extent=0;
    }
    void attach(const std::string& name,std::size_t n,bool create){
        require(!ptr&&n&&n<fixed_bit,"mapping state/extent");valid_name(name);extent=n;
        try{
#ifdef _WIN32
            const auto w=wide("Local\\"+name);
            if(create){handle=CreateFileMappingW(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,static_cast<DWORD>(n),w.c_str());if(!handle)throw os_error("CreateFileMappingW");const DWORD result=GetLastError();require(result!=ERROR_ALREADY_EXISTS,"mapping already exists");}
            else{handle=OpenFileMappingW(FILE_MAP_READ|FILE_MAP_WRITE,FALSE,w.c_str());if(!handle)throw os_error("OpenFileMappingW");}
            auto* view=MapViewOfFileEx(handle,FILE_MAP_READ|FILE_MAP_WRITE,0,0,n,reinterpret_cast<void*>(static_cast<std::uintptr_t>(base)));if(!view)throw os_error("MapViewOfFileEx fixed address");ptr=static_cast<std::byte*>(view);
#else
            os_name="/"+name;fd=shm_open(os_name.c_str(),create?O_RDWR|O_CREAT|O_EXCL:O_RDWR,0600);if(fd<0)throw os_error("shm_open");owner=create;
            if(create&&ftruncate(fd,static_cast<off_t>(n))!=0)throw os_error("ftruncate");
            struct stat st{};if(fstat(fd,&st)!=0)throw os_error("fstat");require(static_cast<std::uint64_t>(st.st_size)==n,"mapping extent mismatch");
            // Hint only: never MAP_FIXED, which could destroy an existing mapping.
            auto* view=mmap(reinterpret_cast<void*>(static_cast<std::uintptr_t>(base)),n,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);if(view==MAP_FAILED)throw os_error("mmap");ptr=static_cast<std::byte*>(view);
#endif
            require(reinterpret_cast<std::uintptr_t>(ptr)==base,"fixed address unavailable");
        }catch(...){reset();throw;}
    }
    std::span<std::byte> bytes(){require(ptr!=nullptr,"mapping not attached");return {ptr,extent};}
};
inline void run_child(const std::string& executable,const std::vector<std::string>& args){
#ifdef _WIN32
    (void)executable;std::vector<wchar_t> path(32768);DWORD len=GetModuleFileNameW(nullptr,path.data(),static_cast<DWORD>(path.size()));require(len&&len<path.size(),"GetModuleFileNameW");std::wstring exe(path.data(),len),cmd=L"\""+exe+L"\"";for(auto& a:args)cmd+=L" "+wide(a);STARTUPINFOW si{};si.cb=sizeof(si);PROCESS_INFORMATION pi{};if(!CreateProcessW(exe.c_str(),cmd.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,&si,&pi))throw os_error("CreateProcessW");CloseHandle(pi.hThread);DWORD wait=WaitForSingleObject(pi.hProcess,30000),code=1;if(wait!=WAIT_OBJECT_0){TerminateProcess(pi.hProcess,1);WaitForSingleObject(pi.hProcess,INFINITE);}else if(!GetExitCodeProcess(pi.hProcess,&code))code=1;CloseHandle(pi.hProcess);require(wait==WAIT_OBJECT_0&&code==0,"external process failed/timed out");
#else
    std::string exe=std::filesystem::absolute(executable).string();std::vector<std::string> storage{exe};storage.insert(storage.end(),args.begin(),args.end());std::vector<char*> av;for(auto& a:storage)av.push_back(a.data());av.push_back(nullptr);pid_t pid=fork();if(pid<0)throw os_error("fork");if(pid==0){execv(exe.c_str(),av.data());_exit(127);}int status=0;auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(30);for(;;){pid_t got=waitpid(pid,&status,WNOHANG);if(got==pid)break;if(got<0&&errno==EINTR)continue;if(got<0||std::chrono::steady_clock::now()>deadline){kill(pid,SIGKILL);while(waitpid(pid,&status,0)<0&&errno==EINTR){}throw std::runtime_error("external process failed/timed out");}std::this_thread::sleep_for(std::chrono::milliseconds(1));}require(WIFEXITED(status)&&WEXITSTATUS(status)==0,"external process failed");
#endif
}
inline int child_main(int argc,char** argv){require(argc==8,"child arguments");const std::string name=argv[2];const id n=bound(std::stoull(argv[3])),w=bound(std::stoull(argv[4]));const word expected_addr=std::stoull(argv[5]),expected_value=std::stoull(argv[6]),replacement=std::stoull(argv[7]);Layout l(n,w);Mapping mapping;mapping.attach(name,l.total,false);auto mem=mapping.bytes();word addr=get(mem,l.chain);require(addr==expected_addr&&addr>=base&&addr-base<l.total&&l.value_offset(static_cast<id>(addr-base)),"external address mismatch");require(get(mem,l.native_ref)==l.address(l.values)&&get(mem,l.nullable)==0,"external native reference/null slot");
    // Address is an actual native pointer in this process. Byte access avoids
    // claiming portable cross-process lifetime for an arbitrary C++ Block object.
    auto* p=reinterpret_cast<void*>(static_cast<std::uintptr_t>(addr));word value=0;std::memcpy(&value,p,sizeof value);require(value==expected_value,"external dereference mismatch");std::memcpy(p,&replacement,sizeof replacement);return 0;
}
inline void external_roundtrip(const std::string& executable,const std::string& name,const Layout& l,std::span<std::byte> mem){word addr=get(mem,l.chain);require(addr>=base&&addr-base<l.total&&l.value_offset(static_cast<id>(addr-base)),"parent pointer");id off=static_cast<id>(addr-base);word value=get(mem,off),replacement=value^0xF00DFACEA5A55A5Aull;run_child(executable,{"--child",name,std::to_string(l.objects),std::to_string(l.slots-2),std::to_string(addr),std::to_string(value),std::to_string(replacement)});require(get(mem,off)==replacement,"external write not visible");put(mem,off,value);}
} // namespace v5abi
