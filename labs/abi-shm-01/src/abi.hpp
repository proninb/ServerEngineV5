#pragma once
#include "fixture.hpp"
#include <array>
#include <bit>
#include <cstring>
#include <functional>
#include <unordered_map>
#include <memory>
namespace v5abi {
using namespace v5lab;
using word=std::uint64_t;
using Words=std::vector<word>;
constexpr word base=0x0000020000000000ull;
constexpr id fixed_bit=0x80000000u;
static_assert(sizeof(void*)==8 && sizeof(std::uintptr_t)==8 && std::endian::native==std::endian::little);
inline id bound(std::uint64_t n){require(n<fixed_bit,"ABI byte extent exceeds lab 31-bit limit");return static_cast<id>(n);}
inline id aligned(id n,id a){require(a&&!(a&(a-1)),"alignment");return bound((word(n)+a-1)&~word(a-1));}
struct Shape{ id size,align; };
struct Record{ Shape shape;std::vector<id> offsets; };
// Restricted native x64 ABI: nonempty nonvirtual bases without reusable tail
// padding, natural alignment, no packing, bitfields, vptrs or empty bases.
inline Shape array(Shape s,id n){require(n&&s.size&&s.align&&!(s.align&(s.align-1))&&s.size%s.align==0,"array shape");return {bound(word(s.size)*n),s.align};}
inline Record record(std::span<const Shape> fields,bool is_union=false){require(!fields.empty(),"empty record excluded");Record r{{0,1},{}};for(auto s:fields){require(s.size&&s.align&&!(s.align&(s.align-1))&&s.size%s.align==0,"field shape");id off=is_union?0:aligned(r.shape.size,s.align);r.offsets.push_back(off);r.shape.size=(std::max)(r.shape.size,bound(word(off)+s.size));r.shape.align=(std::max)(r.shape.align,s.align);}r.shape.size=aligned(r.shape.size,r.shape.align);return r;}
struct BaseA {word stamp;};
struct BaseB {word flags;};
struct Cell {std::uint16_t samples[2];std::uint32_t status;};
union Payload {word raw;double real;};
template<std::size_t N>struct Block:BaseA,BaseB {
    Cell cells[N]; word values[N]; word* slots[N]; word& native_ref; word* chain;word* nullable;Payload payload;
    Block():BaseA{},BaseB{},cells{},values{},slots{},native_ref(values[0]),chain(nullptr),nullable(nullptr),payload{0}{}
};
struct Layout {
    id objects,slots,stride,total,alignment;id stamp,flags,cells,values,refs,native_ref,chain,nullable,payload;
    Layout(id n,id width):objects(n),slots(bound(word(width)+2)){
        require(n&&width,"layout dimensions");
        constexpr Shape u16{2,2},u32{4,4},u64{8,8},ptr{8,8},dbl{8,8};
        const auto cell=record(std::array{array(u16,2),u32});const auto un=record(std::array{u64,dbl},true);
        const auto a=record(std::array{u64}),b=record(std::array{u64});
        const auto block=record(std::array{a.shape,b.shape,array(cell.shape,slots),array(u64,slots),array(ptr,slots),ptr,ptr,ptr,un.shape});
        stride=block.shape.size;alignment=block.shape.align;total=bound(word(n)*stride);
        stamp=block.offsets[0];flags=block.offsets[1];cells=block.offsets[2];values=block.offsets[3];refs=block.offsets[4];native_ref=block.offsets[5];chain=block.offsets[6];nullable=block.offsets[7];payload=block.offsets[8];
    }
    id root(id o)const{require(o&&o<=objects,"object WHERE");return (o-1)*stride;}
    id value(id o,id p)const{require(p&&p<=slots,"value path");return root(o)+values+(p-1)*8;}
    id target(id o,id p)const{require(p&&p<=slots,"target path");return root(o)+refs+(p-1)*8;}
    bool value_offset(id o)const{return o<total&&o%stride>=values&&o%stride<refs&&(o%stride-values)%8==0;}
    bool target_offset(id o)const{return o<total&&o%stride>=refs&&o%stride<native_ref&&(o%stride-refs)%8==0;}
    bool pointer_offset(id o)const{return target_offset(o)||(o<total&&(o%stride==native_ref||o%stride==chain||o%stride==nullable));}
    word address(id o)const{return base+o;}
};
template<std::size_t N> Layout native_probe(id count){
    Block<N> b;Layout l(count,static_cast<id>(N-2));const auto start=reinterpret_cast<std::uintptr_t>(&b);auto off=[&](const auto& x){return bound(reinterpret_cast<std::uintptr_t>(&x)-start);};
    require(sizeof(b)==l.stride&&alignof(Block<N>)==l.alignment&&sizeof(Cell)==8&&alignof(Cell)==4&&sizeof(Payload)==8&&alignof(Payload)==8,"native size/alignment");
    require(off(static_cast<BaseA&>(b))==l.stamp&&off(static_cast<BaseB&>(b))==l.flags&&off(b.cells)==l.cells&&off(b.values)==l.values&&off(b.slots)==l.refs&&off(b.chain)==l.chain&&off(b.nullable)==l.nullable&&off(b.payload)==l.payload,"native member/base offsets");
    require(off(b.cells[0].samples[1])==l.cells+2&&off(b.cells[0].status)==l.cells+4&&off(b.cells[1])==l.cells+8&&off(b.values[N-1])==l.values+(N-1)*8&&off(b.slots[N-1])==l.refs+(N-1)*8,"native nested array offsets");
    word representation=0;std::memcpy(&representation,reinterpret_cast<const std::byte*>(&b)+l.native_ref,8);require(representation==reinterpret_cast<std::uintptr_t>(&b.values[0]),"native reference slot representation");b.native_ref=991;require(b.values[0]==991,"native reference access");return l;
}
inline word get(std::span<const std::byte> mem,id offset){require(offset<=mem.size()&&8<=mem.size()-offset,"read bounds");word w;std::memcpy(&w,mem.data()+offset,8);return w;}
inline void put(std::span<std::byte> mem,id offset,word w){require(offset<=mem.size()&&8<=mem.size()-offset,"write bounds");std::memcpy(mem.data()+offset,&w,8);}
inline word hash_words(std::span<const word> a){word h=14695981039346656037ull;for(word x:a)h=(h^x)*1099511628211ull;return h;}
inline word state_hash(std::span<const std::byte> a){word h=14695981039346656037ull;for(std::size_t i=0;i<a.size();i+=8){word w;std::memcpy(&w,a.data()+i,8);h=(h^w)*1099511628211ull;}return h;}
inline word pack(id a,id b){return word(a)|(word(b)<<32);}
inline id low(word w){return static_cast<id>(w);}
inline id high(word w){return static_cast<id>(w>>32);}
struct Plan{bool shared;Words direct,recipes,domains,skips;word logical;};
inline Plan compile(const Structural& m,const Layout& l,bool shared){
    require(m.mode==Structural::Mode::declarative&&m.objects.size()==l.objects,"model/layout mismatch");Plan p{shared,{},{},{},{},m.size()};
    auto dense=[&](Link x){p.direct.push_back(pack(l.value(x.source.object,x.source.path),l.target(x.target.object,x.target.path)));};
    if(!shared){p.direct.reserve(m.size());m.visit([&](id,Link x){dense(x);});return p;}
    p.direct.reserve(m.dense.size());p.domains.reserve(m.runs.size()*3);p.skips.reserve(m.skips.size());std::unordered_map<id,id> cache;
    m.visit_groups([&](id,std::span<const Link> xs){for(auto x:xs)dense(x);},[&](id,id o,std::span<const Rule> rules,std::span<const id> skips){auto [it,inserted]=cache.try_emplace(m.objects[o-1].type,narrow(p.recipes.size()));if(inserted)for(auto r:rules){const id a=r.source_root?(fixed_bit|l.value(r.source_root,r.source_path)):l.value(1,r.source_path);p.recipes.push_back(pack(a,l.target(1,r.target_path)));}p.domains.push_back(pack(l.root(o),it->second));p.domains.push_back(pack(narrow(rules.size()),narrow(p.skips.size())));p.domains.push_back(skips.size());p.skips.insert(p.skips.end(),skips.begin(),skips.end());});return p;
}
constexpr word magic=0x563541424953484dull,generation=0x2026120702ull;constexpr std::size_t header=16;
inline Words encode(const Plan& p,const Layout& l){Words out;out.reserve(header+p.direct.size()+p.recipes.size()+p.domains.size()+p.skips.size()+1);out={magic,1,generation,base,l.objects,l.slots,l.stride,l.total,p.shared?1ull:0ull,p.logical,p.direct.size(),p.recipes.size(),p.domains.size(),p.skips.size(),l.native_ref,0};for(auto v:{&p.direct,&p.recipes,&p.domains,&p.skips})out.insert(out.end(),v->begin(),v->end());out.push_back(hash_words(out));return out;}
struct View{std::span<const word> direct,recipes,domains,skips;word logical;};
// Trusted compiler artifact with integrity, bounds, shape and generation checks.
// Not a complete hostile-input proof (duplicate targets in resealed artifacts).
inline View open(std::span<const word> b,const Layout& l,word gen=generation){
    require(b.size()>=header+1,"truncated header");require(b[0]==magic&&b[1]==1&&b[2]==gen&&b[3]==base&&b[4]==l.objects&&b[5]==l.slots&&b[6]==l.stride&&b[7]==l.total&&b[8]<=1&&b[14]==l.native_ref&&b[15]==0,"header mismatch");require(b.back()==hash_words(b.first(b.size()-1)),"integrity");std::size_t at=header;auto section=[&](word n){require(n<=b.size()-1-at,"section bounds");auto s=b.subspan(at,static_cast<std::size_t>(n));at+=s.size();return s;};View v{section(b[10]),section(b[11]),section(b[12]),section(b[13]),b[9]};require(at==b.size()-1&&v.domains.size()%3==0&&v.logical<=word(l.objects)*l.slots,"section shape");require(b[8]|| (v.recipes.empty()&&v.domains.empty()&&v.skips.empty()),"dense sections");
    for(auto x:v.direct)require(l.value_offset(low(x))&&l.target_offset(high(x)),"direct ABI offsets");
    for(auto x:v.recipes){id s=low(x),t=high(x);require((s&fixed_bit)?l.value_offset(s&~fixed_bit):(s<l.stride&&l.value_offset(s)),"recipe source");require(t<l.stride&&l.target_offset(t),"recipe target");}
    word count=v.direct.size();std::size_t skip_end=0;id last_root=0;for(std::size_t i=0;i<v.domains.size();i+=3){id root=low(v.domains[i]),start=high(v.domains[i]),n=low(v.domains[i+1]),s=high(v.domains[i+1]);word k=v.domains[i+2];require(root<l.total&&root%l.stride==0&&(!i||root>last_root),"domain root");last_root=root;require(n&&start<=v.recipes.size()&&n<=v.recipes.size()-start&&s==skip_end&&s<=v.skips.size()&&k<n&&k<=v.skips.size()-s,"domain extent");word last=0;for(std::size_t j=0;j<k;++j){word x=v.skips[s+j];require(x<n&&(!j||x>last),"skip order");last=x;}skip_end+=static_cast<std::size_t>(k);count+=n-k;}require(skip_end==v.skips.size()&&count==v.logical,"logical count");return v;
}
inline void init(const Layout& l,std::span<std::byte> mem){for(id o=1;o<=l.objects;++o){id r=l.root(o);put(mem,r+l.stamp,o);put(mem,r+l.flags,0xA5);put(mem,r+l.cells,0x123400020001ull);put(mem,r+l.values,word(o)*17+3);put(mem,r+l.values+(l.slots-2)*8,word(o)*31+7);put(mem,r+l.native_ref,l.address(r+l.values));put(mem,r+l.payload,0xFEDCBA98);}}
inline void execute(const View& v,const Layout& l,std::span<std::byte> mem){require(mem.size()==l.total,"destination extent");init(l,mem);for(word x:v.direct)put(mem,high(x),l.address(low(x)));for(std::size_t i=0;i<v.domains.size();i+=3){id r=low(v.domains[i]),start=high(v.domains[i]),n=low(v.domains[i+1]),s=high(v.domains[i+1]);std::size_t k=static_cast<std::size_t>(v.domains[i+2]),e=0;for(id j=0;j<n;++j){if(e<k&&v.skips[s+e]==j){++e;continue;}word x=v.recipes[start+j];id a=low(x);put(mem,r+high(x),l.address((a&fixed_bit)?(a&~fixed_bit):r+a));}}
    // One known alias dependency per object, after all direct/default bindings.
    for(id o=1;o<=l.objects;++o){id r=l.root(o);word a=get(mem,r+l.refs);require(a>=base&&a-base<l.total&&l.value_offset(static_cast<id>(a-base)),"chain source unbound");put(mem,r+l.chain,a);}
}
// Generic alias fixture resolver (bounded depth, transactional writes). No pointer
// arithmetic or unrestricted dereference of an unvalidated stored address.
struct Alias {id target,source;bool from_slot,allow_null;};
inline void resolve_aliases(const Layout& l,std::span<std::byte> mem,std::span<const Alias> ops){
    std::unordered_map<id,std::size_t> by_target;for(std::size_t i=0;i<ops.size();++i){const auto& a=ops[i];require(l.pointer_offset(a.target)&&(!a.allow_null||a.target%l.stride==l.nullable)&& (a.from_slot?l.pointer_offset(a.source):l.value_offset(a.source)),"alias shape");require(by_target.emplace(a.target,i).second,"duplicate alias target");}
    std::vector<unsigned char> state(ops.size());Words result(ops.size());std::function<word(std::size_t,unsigned)> solve=[&](std::size_t i,unsigned depth)->word{require(depth<128&&state[i]!=1,"alias cycle/depth");if(state[i]==2)return result[i];state[i]=1;const auto& a=ops[i];word v;if(a.from_slot){auto it=by_target.find(a.source);v=it==by_target.end()?get(mem,a.source):solve(it->second,depth+1);}else v=l.address(a.source);require((!v&&a.allow_null)||(v>=base&&v-base<l.total&&l.value_offset(static_cast<id>(v-base))),"null/invalid alias referent");state[i]=2;return result[i]=v;};for(std::size_t i=0;i<ops.size();++i)solve(i,0);for(std::size_t i=0;i<ops.size();++i)put(mem,ops[i].target,result[i]);
}
} // namespace v5abi
