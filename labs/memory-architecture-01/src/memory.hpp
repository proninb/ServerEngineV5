#pragma once
#include "oracle.hpp"
#include <fstream>
#include <numeric>
#include <exception>
namespace v5mem {
using namespace v5abi;
using Clock=std::chrono::steady_clock;
inline double elapsed(Clock::time_point t){return std::chrono::duration<double,std::milli>(Clock::now()-t).count();}
inline id page_size(){
#ifdef _WIN32
    SYSTEM_INFO s{};GetSystemInfo(&s);return s.dwPageSize;
#else
    auto n=sysconf(_SC_PAGESIZE);require(n>0,"page size");return bound(static_cast<word>(n));
#endif
}
// Partition by whole objects, at actual page-aligned boundaries. Worker-local
// records contain only writes to their own range. All reads of source addresses
// are arithmetic; the final fixture alias reads only its own object.
struct Partition {id begin,end;Words direct;std::vector<id> domains;};
inline std::vector<Partition> partition(const View& v,const Layout& l,unsigned requested){
    require(requested>=1&&requested<=32,"workers");const id grain=page_size()/std::gcd(page_size(),l.stride);const id blocks=l.objects/grain;
    const unsigned lanes=(std::max)(1u,(std::min)(requested,static_cast<unsigned>(blocks)));
    std::vector<Partition> out;for(unsigned i=0;i<lanes;++i){const id b=static_cast<id>(word(blocks)*i/lanes)*grain,e=i+1==lanes?l.objects:static_cast<id>(word(blocks)*(i+1)/lanes)*grain;out.push_back({b,e,{},{}});}
    auto lane=[&](id root)->Partition&{auto it=std::upper_bound(out.begin(),out.end(),root,[](id x,const Partition& p){return x<p.begin;});require(it!=out.begin(),"partition root");--it;require(root<it->end,"partition extent");return *it;};
    // Two passes over dense exceptions only, exact reservation. No logical expansion.
    std::vector<std::size_t> counts(out.size());for(word x:v.direct)++counts[static_cast<std::size_t>(&lane(high(x)/l.stride)-out.data())];for(std::size_t i=0;i<out.size();++i)out[i].direct.reserve(counts[i]);
    for(word x:v.direct)lane(high(x)/l.stride).direct.push_back(x);
    for(std::size_t i=0;i<v.domains.size();i+=3)lane(low(v.domains[i])/l.stride).domains.push_back(bound(i));
    return out;
}
inline void execute_partition(const View& v,const Layout& l,std::span<std::byte> mem,const Partition& p){
    for(id i=p.begin;i<p.end;++i){id r=i*l.stride;word o=word(i)+1;put(mem,r+l.stamp,o);put(mem,r+l.flags,0xA5);put(mem,r+l.cells,0x123400020001ull);put(mem,r+l.values,o*17+3);put(mem,r+l.values+(l.slots-2)*8,o*31+7);put(mem,r+l.native_ref,l.address(r+l.values));put(mem,r+l.payload,0xFEDCBA98);}
    for(word x:p.direct)put(mem,high(x),l.address(low(x)));
    for(id i:p.domains){id r=low(v.domains[i]),start=high(v.domains[i]),n=low(v.domains[i+1]),s=high(v.domains[i+1]);auto k=v.domains[i+2];std::size_t e=0;for(id j=0;j<n;++j){if(e<k&&v.skips[s+e]==j){++e;continue;}word x=v.recipes[start+j];id a=low(x);put(mem,r+high(x),l.address((a&fixed_bit)?(a&~fixed_bit):r+a));}}
    for(id i=p.begin;i<p.end;++i){id r=i*l.stride;word a=get(mem,r+l.refs);require(a>=base&&a-base<l.total&&l.value_offset(static_cast<id>(a-base)),"partition alias source");put(mem,r+l.chain,a);}
}
inline void parallel_execute(const View& v,const Layout& l,std::span<std::byte> mem,const std::vector<Partition>& ps){
    require(mem.size()==l.total&&!ps.empty(),"parallel extent");std::vector<std::exception_ptr> errors(ps.size());std::vector<std::jthread> threads;threads.reserve(ps.size());for(std::size_t i=0;i<ps.size();++i)threads.emplace_back([&,i]{try{execute_partition(v,l,mem,ps[i]);}catch(...){errors[i]=std::current_exception();}});threads.clear();for(auto& e:errors)if(e)std::rethrow_exception(e);
}
struct Scratch {std::filesystem::path dir;Scratch(){dir=std::filesystem::path(unique_name());require(std::filesystem::create_directory(dir),"scratch exists");}~Scratch(){std::error_code e;std::filesystem::remove_all(dir,e);}std::filesystem::path path(const char* s)const{return dir/s;}};
inline void write_image(const std::filesystem::path& p,std::span<const std::byte> b){std::ofstream f(p,std::ios::binary|std::ios::trunc);require(bool(f),"image create");f.write(reinterpret_cast<const char*>(b.data()),static_cast<std::streamsize>(b.size()));f.close();require(bool(f),"image write/close");}
inline void read_image(const std::filesystem::path& p,std::span<std::byte> b){require(std::filesystem::file_size(p)==b.size(),"image extent");std::ifstream f(p,std::ios::binary);require(bool(f),"image open");f.read(reinterpret_cast<char*>(b.data()),static_cast<std::streamsize>(b.size()));require(bool(f),"image read");}
// File-backed, shared writable view, never COW and never the master image.
class FileMapping {
    std::byte* ptr=nullptr;std::size_t size=0;
#ifdef _WIN32
    HANDLE file=INVALID_HANDLE_VALUE,handle=nullptr;
#else
    int fd=-1;
#endif
public:
    FileMapping()=default;FileMapping(const FileMapping&)=delete;FileMapping& operator=(const FileMapping&)=delete;~FileMapping(){reset();}
    void reset() noexcept {
#ifdef _WIN32
        if(ptr)UnmapViewOfFile(ptr);
        if(handle)CloseHandle(handle);
        if(file!=INVALID_HANDLE_VALUE)CloseHandle(file);
        handle=nullptr;file=INVALID_HANDLE_VALUE;
#else
        if(ptr)munmap(ptr,size);
        if(fd>=0)close(fd);
        fd=-1;
#endif
        ptr=nullptr;size=0;
    }
    void attach(const std::filesystem::path& p,const std::string& name,std::size_t n){require(!ptr&&n&&n<fixed_bit,"file mapping extent");valid_name(name);require(std::filesystem::file_size(p)==n,"working file extent");size=n;
        try{
#ifdef _WIN32
            file=CreateFileW(p.c_str(),GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);if(file==INVALID_HANDLE_VALUE)throw os_error("working image open");auto w=wide("Local\\"+name);handle=CreateFileMappingW(file,nullptr,PAGE_READWRITE,0,0,w.c_str());if(!handle)throw os_error("working image mapping");require(GetLastError()!=ERROR_ALREADY_EXISTS,"mapping collision");auto* q=MapViewOfFileEx(handle,FILE_MAP_READ|FILE_MAP_WRITE,0,0,n,reinterpret_cast<void*>(static_cast<std::uintptr_t>(base)));if(!q)throw os_error("file fixed view");ptr=static_cast<std::byte*>(q);
#else
            fd=::open(p.c_str(),O_RDWR);if(fd<0)throw os_error("working image open");auto* q=mmap(reinterpret_cast<void*>(static_cast<std::uintptr_t>(base)),n,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);if(q==MAP_FAILED)throw os_error("working image mmap");ptr=static_cast<std::byte*>(q);
#endif
            require(reinterpret_cast<std::uintptr_t>(ptr)==base,"file fixed address unavailable");
        }catch(...){reset();throw;}
    }
    std::span<std::byte> bytes(){require(ptr,"file mapping not attached");return {ptr,size};}
};
} // namespace v5mem
