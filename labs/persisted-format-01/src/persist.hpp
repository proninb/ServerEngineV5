#pragma once
#include "region.hpp"
#include "index.hpp"
#include <random>
#include <climits>
#include <optional>
namespace v5persist {
using namespace v5region;
using v5index::RuleIndex; using v5index::Selector; using v5index::Descriptor; using v5index::Interval;
// x64 little-endian wire schema. Never persist vector, pointer, size_t or pair.
// Checksums are noncryptographic accidental-damage detection, not authentication.
struct Identity {word low{},high{}; bool operator==(const Identity&) const=default; bool valid()const{return low||high;}};
inline Identity new_identity(){std::random_device rd;std::uniform_int_distribution<word> d;Identity x{d(rd),d(rd)};require(x.valid(),"zero identity");return x;}
struct Who {id who,where;};
static_assert(sizeof(Who)==8&&sizeof(Type)==12&&sizeof(Object)==8&&sizeof(Rule)==16&&sizeof(Link)==20&&sizeof(Range)==24&&sizeof(Selector)==12&&sizeof(Descriptor)==8&&sizeof(Interval)==8&&CHAR_BIT==8);
static_assert(std::is_trivially_copyable_v<Who>&&std::is_trivially_copyable_v<Type>&&std::is_trivially_copyable_v<Object>&&std::is_trivially_copyable_v<Rule>&&std::is_trivially_copyable_v<Link>&&std::is_trivially_copyable_v<Range>&&std::is_trivially_copyable_v<Selector>&&std::is_trivially_copyable_v<Descriptor>&&std::is_trivially_copyable_v<Interval>);
constexpr word magic_file=0x314e494235564553ull, schema=1;
constexpr std::size_t header_words=16, desc_words=4;
constexpr word compiled_kind=1,runtime_kind=2;
enum Col : std::size_t {types,definitions,objects,who,dense,runs,skips,directory,object_offsets,object_handles,object_struct_offsets,object_descriptors,file_offsets,file_handles,file_struct_offsets,file_descriptors,selectors,intervals,column_count};
constexpr std::array<std::size_t,column_count> strides{12,16,8,8,20,24,4,4,4,4,4,8,4,4,4,8,12,8};
inline word hash_bytes(std::span<const std::byte> s){word h=14695981039346656037ull;std::size_t i=0;for(;s.size()-i>=8;i+=8){word x;std::memcpy(&x,s.data()+i,8);h=(h^x)*1099511628211ull;}if(i<s.size()){word x=0;std::memcpy(&x,s.data()+i,s.size()-i);h=(h^x)*1099511628211ull;}return h;}
inline word abi_fingerprint(const Layout& l){std::array<word,16> x{base,page_size(),l.slots,l.stride,l.alignment,l.stamp,l.flags,l.cells,l.values,l.refs,l.native_ref,l.chain,l.nullable,l.payload,sizeof(void*),1};return hash_words(x);}
inline word read_word(std::span<const std::byte> b,std::size_t i){require(i<b.size()/8,"header bounds");word x;std::memcpy(&x,b.data()+8*i,8);return x;}
inline std::size_t align8(std::size_t x){require(x<=std::numeric_limits<std::size_t>::max()-7,"alignment overflow");return (x+7)&~std::size_t(7);}
struct Meta {Identity project,publish;id n,width,links,files;word abi;bool operator==(const Meta&)const=default;};
struct Section {std::span<const std::byte> bytes;std::size_t stride;};
template<class T> Section section(std::span<const T> s){return {std::as_bytes(s),sizeof(T)};}
template<class T> Section section(const std::vector<T>& s){return section(std::span<const T>(s));}
inline Section empty_section(std::size_t stride){return {{},stride};}
// File emission uses borrowed source columns. No combined encoded payload vector.
inline void write_file(const std::filesystem::path& path,word kind,const Meta& m,std::span<const Section> sections){
    require(m.project.valid()&&m.publish.valid(),"identity required");
    std::vector<word> h(header_words+desc_words*sections.size());h[0]=magic_file;h[1]=schema;h[2]=kind;h[3]=m.project.low;h[4]=m.project.high;h[5]=m.publish.low;h[6]=m.publish.high;h[7]=m.abi;h[8]=m.n;h[9]=m.width;h[10]=m.links;h[11]=m.files;h[12]=sections.size();h[13]=h.size()*8;std::size_t extent=static_cast<std::size_t>(h[13]);
    for(std::size_t i=0;i<sections.size();++i){auto s=sections[i];require(s.stride&&s.bytes.size()%s.stride==0&&s.bytes.size()<=std::numeric_limits<std::size_t>::max()-extent,"section size");auto d=header_words+desc_words*i;h[d]=extent;h[d+1]=s.bytes.size()/s.stride;h[d+2]=s.stride;h[d+3]=hash_bytes(s.bytes);extent=align8(extent+s.bytes.size());}
    h[14]=extent;h[15]=0;h[15]=hash_words(h);
    require(!std::filesystem::exists(path),"staged file already exists");std::ofstream f(path,std::ios::binary|std::ios::trunc);require(bool(f),"create artifact");auto write=[&](std::span<const std::byte> b){if(!b.empty()){require(b.size()<=static_cast<std::size_t>(std::numeric_limits<std::streamsize>::max()),"stream size");f.write(reinterpret_cast<const char*>(b.data()),static_cast<std::streamsize>(b.size()));require(bool(f),"write artifact");}};write(std::as_bytes(std::span(h)));std::array<std::byte,8> zero{};for(auto s:sections){write(s.bytes);write(std::span(zero).first(align8(s.bytes.size())-s.bytes.size()));}f.close();require(bool(f)&&std::filesystem::file_size(path)==extent,"close artifact");
}
// Read-only view owns the mapping; no mutable access, no heap payload allocation.
// Windows denies concurrent write/delete; POSIX requires a cooperative immutable-file owner, see contract.
class ReadMapping {
    const std::byte* ptr=nullptr;std::size_t size=0;
#ifdef _WIN32
    HANDLE file=INVALID_HANDLE_VALUE, mapping=nullptr;
#else
    int fd=-1;
#endif
public:
    ReadMapping()=default;ReadMapping(const ReadMapping&)=delete;ReadMapping& operator=(const ReadMapping&)=delete;~ReadMapping(){reset();}
    void reset()noexcept{
#ifdef _WIN32
        if(ptr)UnmapViewOfFile(ptr);
        if(mapping)CloseHandle(mapping);
        if(file!=INVALID_HANDLE_VALUE)CloseHandle(file);
        mapping=nullptr;file=INVALID_HANDLE_VALUE;
#else
        if(ptr)munmap(const_cast<std::byte*>(ptr),size);
        if(fd>=0)close(fd);
        fd=-1;
#endif
        ptr=nullptr;size=0;
    }
    void open(const std::filesystem::path& p){require(!ptr,"mapping already open");try{
#ifdef _WIN32
        file=CreateFileW(p.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);if(file==INVALID_HANDLE_VALUE)throw os_error("CreateFileW artifact");LARGE_INTEGER n{};if(!GetFileSizeEx(file,&n))throw os_error("GetFileSizeEx");require(n.QuadPart>=static_cast<LONGLONG>(header_words*8)&&static_cast<word>(n.QuadPart)<=std::numeric_limits<std::size_t>::max(),"file extent");size=static_cast<std::size_t>(n.QuadPart);mapping=CreateFileMappingW(file,nullptr,PAGE_READONLY,0,0,nullptr);if(!mapping)throw os_error("CreateFileMappingW artifact");ptr=static_cast<const std::byte*>(MapViewOfFile(mapping,FILE_MAP_READ,0,0,size));if(!ptr)throw os_error("MapViewOfFile artifact");
#else
        fd=::open(p.c_str(),O_RDONLY|O_CLOEXEC);if(fd<0)throw os_error("open artifact");struct stat st{};if(fstat(fd,&st))throw os_error("fstat artifact");require(S_ISREG(st.st_mode)&&st.st_size>=static_cast<off_t>(header_words*8)&&static_cast<word>(st.st_size)<=std::numeric_limits<std::size_t>::max(),"file extent");size=static_cast<std::size_t>(st.st_size);auto q=mmap(nullptr,size,PROT_READ,MAP_PRIVATE,fd,0);if(q==MAP_FAILED)throw os_error("mmap artifact");ptr=static_cast<const std::byte*>(q);
#endif
    }catch(...){reset();throw;}}
    std::span<const std::byte> bytes()const{require(ptr,"mapping closed");return {ptr,size};}
};
struct FileView {Meta meta;std::array<std::span<const std::byte>,column_count> columns{};std::array<word,column_count> hashes{};std::size_t count=0;};
// Constant-size envelope validation before any payload access. Canonical
// contiguous aligned sections, checked multiplication/extent and exact EOF.
inline FileView bind_file(std::span<const std::byte> b,word kind){
    auto r=[&](std::size_t i){return read_word(b,i);};require(b.size()>=header_words*8&&r(0)==magic_file&&r(1)==schema&&r(2)==kind,"format/schema/kind");std::size_t count=kind==compiled_kind?static_cast<std::size_t>(column_count):std::size_t(1);require(r(12)==count&&r(13)==(header_words+desc_words*count)*8&&r(13)<=b.size()&&r(14)==b.size(),"header/extent");
    std::array<word,header_words+desc_words*column_count> h{};std::size_t hw=static_cast<std::size_t>(r(13))/8;for(std::size_t i=0;i<hw;++i)h[i]=r(i);word expected=h[15];h[15]=0;require(hash_words(std::span(h).first(hw))==expected,"header integrity");
    for(auto i:{8u,9u,10u,11u})require(r(i)<max_id,"header ID extent");
    FileView v{{{r(3),r(4)},{r(5),r(6)},static_cast<id>(r(8)),static_cast<id>(r(9)),static_cast<id>(r(10)),static_cast<id>(r(11)),r(7)}};require(v.meta.project.valid()&&v.meta.publish.valid()&&v.meta.n&&v.meta.width&&v.meta.files,"header identity/dimensions");v.count=count;
    std::size_t at=hw*8;for(std::size_t i=0;i<count;++i){auto d=header_words+i*desc_words;std::size_t stride=kind==compiled_kind?strides[i]:8;require(r(d)==at&&r(d+2)==stride&&r(d+1)<=(b.size()-at)/stride,"section bounds/schema");std::size_t n=static_cast<std::size_t>(r(d+1))*stride;v.columns[i]=b.subspan(at,n);v.hashes[i]=r(d+3);auto end=align8(at+n);require(end<=b.size(),"padding extent");for(auto p:b.subspan(at+n,end-at-n))require(p==std::byte{},"padding");at=end;}require(at==b.size(),"trailing data");return v;
}
inline void integrity(const FileView& v){for(std::size_t i=0;i<v.count;++i)require(hash_bytes(v.columns[i])==v.hashes[i],"payload integrity");}
// Access records by value using memcpy: no dependency on std::pair layout or
// on C++ object lifetime inside a mapped file. Never materialize a column.
template<class T> struct Column {std::span<const std::byte> b;std::size_t size()const{return b.size()/sizeof(T);}bool empty()const{return b.empty();}T operator[](std::size_t i)const{require(i<size(),"column bounds");T x;std::memcpy(&x,b.data()+i*sizeof(T),sizeof(T));return x;}Column sub(std::size_t first,std::size_t count)const{require(first<=size()&&count<=size()-first,"column slice");return {b.subspan(first*sizeof(T),count*sizeof(T))};}};
struct Columns {Column<id> offsets,handles,struct_offsets;Column<Descriptor> descriptors;};
struct SemanticView {
    Meta meta;Column<Type> ts;Column<Rule> rules;Column<Object> os;Column<Who> ws;Column<Link> ds;Column<Range> rs;Column<id> ex,dir;Columns oi,fi;Column<Selector> ss;Column<Interval> is;
    explicit SemanticView(const FileView& f):meta(f.meta),ts{f.columns[types]},rules{f.columns[definitions]},os{f.columns[objects]},ws{f.columns[who]},ds{f.columns[dense]},rs{f.columns[runs]},ex{f.columns[skips]},dir{f.columns[directory]},oi{{f.columns[object_offsets]},{f.columns[object_handles]},{f.columns[object_struct_offsets]},{f.columns[object_descriptors]}},fi{{f.columns[file_offsets]},{f.columns[file_handles]},{f.columns[file_struct_offsets]},{f.columns[file_descriptors]}},ss{f.columns[selectors]},is{f.columns[intervals]}{
        require(os.size()==meta.n&&ws.size()==os.size()&&oi.offsets.size()==os.size()+1&&fi.offsets.size()==std::size_t(meta.files)+1,"semantic shape");require((oi.struct_offsets.empty()&&fi.struct_offsets.empty()&&oi.descriptors.empty()&&fi.descriptors.empty()&&ss.empty()&&is.empty())||(oi.struct_offsets.size()==oi.offsets.size()&&fi.struct_offsets.size()==fi.offsets.size()),"index shape");require(dir.empty()||(dir.size()==(std::size_t(meta.links)+255)/256),"directory shape");
    }
    void validate()const{
        require(!ts.empty()&&ts.size()<max_id&&rules.size()<max_id&&ds.size()<max_id&&rs.size()<max_id&&ex.size()<max_id,"semantic column extent");
        std::size_t stop=0;for(std::size_t i=0;i<ts.size();++i){auto t=ts[i];require(t.who&&t.first==stop&&t.count<=rules.size()-stop,"type range");stop+=t.count;}require(stop==rules.size(),"rule coverage");
        id prev=0;for(std::size_t i=0;i<ws.size();++i){auto w=ws[i];require(w.who>prev&&w.where&&w.where<=os.size(),"WHO order/bounds");auto o=os[w.where-1];require(o.who==w.who&&o.type&&o.type<=ts.size(),"WHO/object binding");prev=w.who;}
        std::size_t logical=0,dr=0,sk=0;for(std::size_t j=0;j<rs.size();++j){auto r=rs[j];require(r.first==logical&&r.count&&r.count<=size()-logical,"run coverage");if(!r.root){require(r.base==dr&&r.count<=ds.size()-dr&&!r.skip_count&&!r.skip_first,"dense run");dr+=r.count;}else{require(r.root<=os.size(),"domain root");auto t=ts[os[r.root-1].type-1];require(r.base==t.first&&std::size_t(r.count)+r.skip_count==t.count&&r.skip_first==sk&&r.skip_count<=ex.size()-sk,"domain extent");id last=0;for(id q=0;q<r.skip_count;++q){id k=ex[sk+q];require(k<t.count&&(!q||k>last),"exception order");last=k;}sk+=r.skip_count;}logical+=r.count;}require(logical==size()&&dr==ds.size()&&sk==ex.size(),"semantic coverage");
        if(dir.empty())require(!size()||(rs.size()==1&&!rs[0].root),"missing directory");else{for(std::size_t i=0;i<dir.size();++i){auto r=rs[dir[i]];require(i*256>=r.first&&i*256<std::size_t(r.first)+r.count,"directory entry");}}
        auto endpoint=[&](Endpoint e){return e.object&&e.object<=meta.n&&e.path&&e.path<=std::size_t(meta.width)+2;};
        for(std::size_t i=0;i<ds.size();++i){auto x=ds[i];require(endpoint(x.source)&&endpoint(x.target)&&x.file&&x.file<=meta.files,"dense link bounds");}
        for(std::size_t i=0;i<rules.size();++i){auto r=rules[i];require(r.source_root<=meta.n&&r.source_path&&r.source_path<=std::size_t(meta.width)+2&&r.target_path&&r.target_path<=std::size_t(meta.width)+2&&r.file&&r.file<=meta.files,"rule bounds");}
        for(std::size_t i=0;i<ss.size();++i){auto s=ss[i];require(s.key&&s.count,"selector shape");auto iv=is.sub(s.first,s.count);std::size_t end=0;for(std::size_t j=0;j<iv.size();++j){auto a=iv[j];require(a.count&&a.first>=end,"selector interval order");end=std::size_t(a.first)+a.count;}}
        auto check=[&](const Columns& c,bool files){require(c.offsets[0]==0&&c.offsets[c.offsets.size()-1]==c.handles.size(),"index coverage");if(!c.struct_offsets.empty())require(c.struct_offsets[0]==0&&c.struct_offsets[c.struct_offsets.size()-1]==c.descriptors.size(),"descriptor coverage");for(std::size_t i=1;i<c.offsets.size();++i){auto h=c.handles.sub(c.offsets[i-1],std::size_t(c.offsets[i])-c.offsets[i-1]);id last=0;for(std::size_t j=0;j<h.size();++j){id w=h[j];require(w>last&&w<=size(),"index handle order/bounds");last=w;}if(!c.struct_offsets.empty()){auto d=c.descriptors.sub(c.struct_offsets[i-1],std::size_t(c.struct_offsets[i])-c.struct_offsets[i-1]);id prior=0;for(std::size_t j=0;j<d.size();++j){auto x=d[j];auto r=rs[x.run];require(r.root&&(!j||x.run>prior),"descriptor order/root");prior=x.run;if(x.selector==max_id){require(!files&&r.root==i,"whole domain key");}else{auto sel=ss[x.selector];require(sel.key==i,"selector key");auto iv=is.sub(sel.first,sel.count);auto a=iv[iv.size()-1];require(std::size_t(a.first)+a.count<=std::size_t(r.count)+r.skip_count,"selector rule extent");}}}}};check(oi,false);check(fi,true);
    }
    std::size_t size()const{return meta.links;}
    id find_object(id key)const{std::size_t lo=0,hi=ws.size();while(lo<hi){auto mid=lo+(hi-lo)/2;if(ws[mid].who<key)lo=mid+1;else hi=mid;}if(lo==ws.size())return 0;auto x=ws[lo];require(x.where&&x.where<=os.size(),"WHO index bounds");return x.who==key?x.where:0;}
    Link decode(Range r,id i)const{require(i<r.count,"range rank");if(!r.root)return ds[std::size_t(r.base)+i];auto e=ex.sub(r.skip_first,r.skip_count);std::size_t rank=i;for(std::size_t j=0;j<e.size();++j){if(e[j]>rank)break;++rank;}return bind(rules[std::size_t(r.base)+rank],r.root);}
    Link at(id w)const{require(w&&w<=size(),"link WHERE");if(dir.empty()){require(ds.size()==size(),"dense shape");return ds[w-1];}id i=w-1;std::size_t j=dir[i/256];for(;j<rs.size();++j){auto r=rs[j];if(i>=r.first&&std::size_t(i)-r.first<r.count)return decode(r,i-r.first);if(r.first>i)break;}throw std::runtime_error("directory lookup");}
    template<class F>void visit(F&& f)const{std::size_t end=0;for(std::size_t i=0;i<rs.size();++i){auto r=rs[i];require(r.first==end&&r.count&&r.count<=size()-end,"logical range extent");if(!r.root){auto d=ds.sub(r.base,r.count);for(id j=0;j<r.count;++j)f(r.first+j+1,d[j]);}else{auto e=ex.sub(r.skip_first,r.skip_count);auto rr=rules.sub(r.base,std::size_t(r.count)+r.skip_count);std::size_t k=0,j=0;for(std::size_t q=0;q<rr.size();++q){if(k<e.size()&&e[k]==q){++k;continue;}require(j<r.count,"range skips");f(narrow(end+(++j)),bind(rr[q],r.root));}require(k==e.size()&&j==r.count,"range coverage");}end+=r.count;}require(end==size(),"logical coverage");}
    template<class F>void emit(Descriptor d,F& f)const{auto r=rs[d.run];require(r.root&&std::size_t(r.first)+r.count<=size(),"descriptor run");if(d.selector==max_id){for(id j=0;j<r.count;++j)f(r.first+j+1);return;}auto s=ss[d.selector];auto iv=is.sub(s.first,s.count);auto e=ex.sub(r.skip_first,r.skip_count);std::size_t k=0;for(std::size_t j=0;j<iv.size();++j){auto a=iv[j];std::size_t pos=a.first,end=pos+a.count;require(end<=std::size_t(r.count)+r.skip_count,"selector extent");while(k<e.size()&&e[k]<pos)++k;for(;pos<end;++pos){if(k<e.size()&&e[k]==pos){++k;continue;}require(pos>=k&&pos-k<r.count,"selector rank");f(narrow(std::size_t(r.first)+pos-k+1));}}}
    template<class F>void query(const Columns& c,id key,F&& f)const{require(key&&key<c.offsets.size(),"index key");id p=c.offsets[key-1],end=c.offsets[key];require(p<=end&&end<=c.handles.size(),"index offsets");auto emit_handle=[&](id w){require(w&&w<=size(),"handle bounds");f(w);};if(!c.struct_offsets.empty()){id b=c.struct_offsets[key-1],e=c.struct_offsets[key];require(b<=e&&e<=c.descriptors.size(),"descriptor offsets");for(;b<e;++b){auto d=c.descriptors[b];auto r=rs[d.run];while(p<end&&c.handles[p]<=r.first)emit_handle(c.handles[p++]);emit(d,emit_handle);}}while(p<end)emit_handle(c.handles[p++]);}
    template<class F>void object(id key,F&& f)const{query(oi,key,f);}template<class F>void file(id key,F&& f)const{query(fi,key,f);}
};
inline void write_compiled(const std::filesystem::path& path,const Meta& meta,const Structural& m,const RuleIndex& idx){
    std::vector<Who> w;w.reserve(m.who_index.size());for(auto [key,where]:m.who_index)w.push_back({key,where});std::array<Section,column_count> c{section(m.types),section(m.definitions),section(m.objects),section(w),section(m.dense),section(m.runs),section(m.skips),section(m.directory),section(idx.objects.offsets),section(idx.objects.handles),section(idx.objects.structural_offsets),section(idx.objects.descriptors),section(idx.files.offsets),section(idx.files.handles),section(idx.files.structural_offsets),section(idx.files.descriptors),section(idx.selectors),section(idx.intervals)};
    if(idx.all_dense){c[object_offsets]=section(idx.all_dense->offsets);c[object_handles]=section(idx.all_dense->incidents);c[file_offsets]=section(idx.all_dense->file_offsets);c[file_handles]=section(idx.all_dense->contributions);for(auto i:{object_struct_offsets,object_descriptors,file_struct_offsets,file_descriptors})c[i]=empty_section(strides[i]);}write_file(path,compiled_kind,meta,c);
}
// Explicit pair identity before either payload is interpreted. The inner region
// payload keeps its lab generation constant; outer PublishID is authoritative.
class Pair {
    ReadMapping cm,rm;std::optional<FileView> cv,rv;std::optional<SemanticView> sem;std::optional<RegionView> reg;std::optional<Layout> layout;bool bound_pass=false,integrity_pass=false;
public:
    void map(const std::filesystem::path& dir){cm.open(dir/"compiled.bin");rm.open(dir/"runtime.bin");}
    void bind(Identity project){require(!cv&&!rv&&!sem,"pair already bound");cv=bind_file(cm.bytes(),compiled_kind);rv=bind_file(rm.bytes(),runtime_kind);require(cv->meta==rv->meta&&cv->meta.project==project,"PROJECT_ID/PublishID/ABI mismatch");layout.emplace(cv->meta.n,cv->meta.width);require(abi_fingerprint(*layout)==cv->meta.abi,"native ABI mismatch");bound_pass=true;}
    void verify_integrity(){require(bound_pass&&cv&&rv&&layout&&!sem,"pair not bound or already verified");integrity(*cv);integrity(*rv);integrity_pass=true;}
    void verify(){require(cv&&rv&&layout&&integrity_pass&&!sem,"pair integrity not verified");auto b=rv->columns[0];require(b.size()%8==0&&reinterpret_cast<std::uintptr_t>(b.data())%alignof(word)==0,"runtime alignment");
        // Platform contract: x64 native uint64_t mapped wire words, same as the
        // accepted region executor. No decoded allocation or runtime Plan.
        auto v=open_region({reinterpret_cast<const word*>(b.data()),b.size()/8},*layout);require(v.physical.logical==cv->meta.links,"logical count mismatch");SemanticView s(*cv);s.validate();sem=s;reg=v;}
    const SemanticView& semantic()const{require(sem&&reg,"pair not verified");return *sem;}
    const Layout& abi()const{require(sem&&reg&&layout,"pair not verified");return *layout;}
    void execute(std::span<std::byte> memory,unsigned workers)const{require(sem&&reg&&layout,"pair not verified");region_execute(*reg,*layout,memory,workers);}
};
} // namespace v5persist
