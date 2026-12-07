#pragma once
#include "fixture.hpp"
#include <array>
#include <cstring>
#include <bit>
#include <unordered_map>
namespace v5physical {
using namespace v5lab;
using word=std::uint64_t;
using Words=std::vector<word>;
constexpr word base=0x0000020000000000ull;
constexpr word magic=0x5635504859533031ull;
constexpr word generation=0x2026120701ull;
constexpr id fixed_bit=0x80000000u;
enum class Mode:word {dense=1,structural=2,image=3,sparse=4};
inline word pack(id lo,id hi){return word(lo)|(word(hi)<<32);}
inline id low(word v){return static_cast<id>(v);}
inline id high(word v){return static_cast<id>(v>>32);}
inline word hash(std::span<const word> a){word h=14695981039346656037ull;for(word x:a)h=(h^x)*1099511628211ull;return h;}
// Units are 64-bit words, not byte offsets. Never dereference synthetic addresses.
// Each object: values[width+2], references[width+2], zero reserve[width+2].
struct Layout {
    id objects,slots,stride,total;
    Layout(id n,id width):objects(n),slots(narrow(std::size_t(width)+2)),stride(narrow(std::size_t(slots)*3)),total(narrow(std::size_t(n)*stride)) {require(n&&width&&total<fixed_bit,"layout extent");}
    id root(id o)const{require(o&&o<=objects,"object WHERE");return (o-1)*stride;}
    id value(id o,id p)const{require(p&&p<=slots,"value path");return root(o)+p-1;}
    id target(id o,id p)const{require(p&&p<=slots,"target path");return root(o)+slots+p-1;}
    word address(id off)const{return base+word(off)*8;}
    bool value_offset(id off)const{return off<total&&off%stride<slots;}
    bool target_offset(id off)const{return off<total&&off%stride>=slots&&off%stride<2*slots;}
};
inline word physical_link(const Layout& l,Link x){return pack(l.value(x.source.object,x.source.path),l.target(x.target.object,x.target.path));}
// No expansion for shared rules. Per-domain record: root, recipe start/count,
// exclusion start/count. Source high bit tags fixed absolute word offset.
struct Plan {
    Mode mode;
    Words direct,recipes,domains,skips,images,intervals;
    word compiled_recipes=0,logical=0;
};
inline Plan compile(const Structural& m,const Layout& l,Mode mode){
    require(m.mode==Structural::Mode::declarative&&m.objects.size()==l.objects,"declarative model/layout");
    require(mode==Mode::dense||mode==Mode::structural,"compile mode");
    Plan p{};p.mode=mode;p.logical=m.size();
    if(mode==Mode::dense){p.direct.reserve(m.size());m.visit([&](id,Link x){p.direct.push_back(physical_link(l,x));});p.compiled_recipes=p.direct.size();return p;}
    p.direct.reserve(m.dense.size());p.domains.reserve(m.runs.size()*3);p.skips.reserve(m.skips.size());
    std::unordered_map<id,id> cache; // keyed by frozen nominal Type WHERE
    m.visit_groups([&](id,std::span<const Link> links){for(auto x:links)p.direct.push_back(physical_link(l,x));},[&](id,id o,std::span<const Rule> rules,std::span<const id> skips){
        id t=m.objects[o-1].type;
        auto [it,inserted]=cache.try_emplace(t,narrow(p.recipes.size()));
        if(inserted)for(auto r:rules){require(r.source_path&&r.source_path<=l.slots&&r.target_path&&r.target_path<=l.slots,"rule path");id source=r.source_root?(fixed_bit|l.value(r.source_root,r.source_path)):r.source_path-1;p.recipes.push_back(pack(source,l.slots+r.target_path-1));}
        p.domains.push_back(pack(l.root(o),it->second));p.domains.push_back(pack(narrow(rules.size()),narrow(p.skips.size())));p.domains.push_back(narrow(skips.size()));
        for(auto s:skips)p.skips.push_back(s);
    });p.compiled_recipes=p.direct.size()+p.recipes.size();return p;
}
inline void init_values(const Layout& l,std::span<word> mem){for(id o=1;o<=l.objects;++o)mem[l.root(o)]=word(o)*17+3;}
// Independently computed oracle: uses original declarations, explicit overrides
// and prepared exclusions, not physical compiler or structural traversal.
inline Words oracle(const Prepared& p,const Layout& l){Words mem(l.total);init_values(l,mem);auto put=[&](Link x){mem[l.target(x.target.object,x.target.path)]=l.address(l.value(x.source.object,x.source.path));};for(auto x:p.in.explicit_links)put(x);for(id o=1;o<=l.objects;++o){auto rs=rules_for(p.in,o);auto ex=p.exclusions(o);std::size_t e=0;for(std::size_t i=0;i<rs.size();++i){if(e<ex.size()&&ex[e]==i){++e;continue;}put(bind(rs[i],o));}}return mem;}
// Uniform lab artifact: 16 word header, sections of word records, FNV integrity
// footer. Serialization is little endian on supported x64; not a production ABI.
constexpr std::size_t header=16;
inline Words encode(const Plan& p,const Layout& l){
    static_assert(std::endian::native==std::endian::little);
    Words b; b.reserve(header+p.direct.size()+p.recipes.size()+p.domains.size()+p.skips.size()+p.images.size()+p.intervals.size()+1);
    b={magic,1,static_cast<word>(p.mode),generation,base,l.objects,l.slots,l.total,p.logical,p.direct.size(),p.recipes.size(),p.domains.size(),p.skips.size(),p.images.size(),p.intervals.size(),0};
    for(auto v:{&p.direct,&p.recipes,&p.domains,&p.skips,&p.images,&p.intervals}) {b.insert(b.end(),v->begin(),v->end());}
    b.push_back(hash(b));return b;
}
struct View{Mode mode;std::span<const word> direct,recipes,domains,skips,images,intervals;word logical;};
inline View open(std::span<const word> b,const Layout& l,word expected_generation=generation){
    require(b.size()>=header+1,"truncated header");require(b[0]==magic&&b[1]==1&&b[3]==expected_generation&&b[4]==base&&b[5]==l.objects&&b[6]==l.slots&&b[7]==l.total&&b[15]==0,"header mismatch");require(b[2]>=1&&b[2]<=4,"mode");require(b.back()==hash(b.first(b.size()-1)),"integrity");
    std::size_t at=header;auto section=[&](word n){require(n<=b.size()-1-at,"section bounds");auto s=b.subspan(at,static_cast<std::size_t>(n));at+=s.size();return s;};
    View v{static_cast<Mode>(b[2]),section(b[9]),section(b[10]),section(b[11]),section(b[12]),section(b[13]),section(b[14]),b[8]};require(at==b.size()-1,"trailing records");require(v.logical<=l.total,"logical count");
    if(v.mode==Mode::dense||v.mode==Mode::structural){require(v.images.empty()&&v.intervals.empty(),"program section conflict");if(v.mode==Mode::dense)require(v.recipes.empty()&&v.domains.empty()&&v.skips.empty(),"dense section conflict");
        for(word x:v.direct)require(l.value_offset(low(x))&&l.target_offset(high(x)),"direct offsets");
        for(word x:v.recipes){id a=low(x),t=high(x);require((a&fixed_bit)?l.value_offset(a&~fixed_bit):a<l.slots,"recipe source");require(t>=l.slots&&t<2*l.slots,"recipe target");}
        require(v.domains.size()%3==0,"domain record width");word count=v.direct.size();id prev=0;bool first=true;std::size_t skip_end=0;
        for(std::size_t i=0;i<v.domains.size();i+=3){id root=low(v.domains[i]),start=high(v.domains[i]),n=low(v.domains[i+1]),s=high(v.domains[i+1]);word k=v.domains[i+2];require(root<l.total&&root%l.stride==0&&(first||root>prev),"domain root");first=false;prev=root;require(n&&start<=v.recipes.size()&&n<=v.recipes.size()-start&&s==skip_end&&s<=v.skips.size()&&k<n&&k<=v.skips.size()-s,"domain bounds");word last=0;for(std::size_t j=0;j<k;++j){word x=v.skips[s+j];require(x<n&&(!j||x>last),"skip order");last=x;}skip_end+=static_cast<std::size_t>(k);count+=n-k;}
        require(skip_end==v.skips.size()&&count==v.logical,"logical/domain count");
    }else{require(v.direct.empty()&&v.recipes.empty()&&v.domains.empty()&&v.skips.empty(),"image section conflict");if(v.mode==Mode::image)require(v.images.size()==l.total&&v.intervals.empty(),"image extent");else{std::size_t used=0;word end=0;for(word x:v.intervals){id off=low(x),n=high(x);require(n&&off>=end&&off<=l.total&&n<=l.total-off&&n<=v.images.size()-used,"interval bounds");end=word(off)+n;used+=n;}require(used==v.images.size(),"interval data count");}}
    return v;
}
inline void execute(const View& v,const Layout& l,std::span<word> mem){require(mem.size()==l.total,"destination extent");
    if(v.mode==Mode::image){std::memcpy(mem.data(),v.images.data(),mem.size_bytes());return;}
    if(v.mode==Mode::sparse){std::size_t at=0;for(word x:v.intervals){id off=low(x),n=high(x);std::memcpy(mem.data()+off,v.images.data()+at,std::size_t(n)*sizeof(word));at+=n;}return;}
    init_values(l,mem);for(word x:v.direct)mem[high(x)]=l.address(low(x));
    for(std::size_t i=0;i<v.domains.size();i+=3){id root=low(v.domains[i]),start=high(v.domains[i]),n=low(v.domains[i+1]),s=high(v.domains[i+1]);std::size_t k=static_cast<std::size_t>(v.domains[i+2]),e=0;for(id j=0;j<n;++j){if(e<k&&v.skips[s+e]==j){++e;continue;}word x=v.recipes[start+j];id a=low(x);mem[root+high(x)]=l.address((a&fixed_bit)?(a&~fixed_bit):root+a);}}
}
inline Plan image_from(const Plan& program,const Layout& l,Mode mode){require(mode==Mode::image||mode==Mode::sparse,"image mode");
    // Fresh PUBLISH simulation: complete program preparation and execution are charged.
    View v{program.mode,program.direct,program.recipes,program.domains,program.skips,program.images,program.intervals,program.logical};Words mem(l.total);execute(v,l,mem);
    Plan p{};p.mode=mode;p.logical=program.logical;p.compiled_recipes=program.compiled_recipes;
    if(mode==Mode::image){p.images=std::move(mem);return p;}
    p.images.reserve(static_cast<std::size_t>(program.logical)+l.objects);p.intervals.reserve(std::size_t(l.objects)*3);
    // Store initialized intervals only (nonzero spans, no unused zero reserve).
    // This is deliberately a full scan; the cost is measured, not hidden.
    for(std::size_t i=0;i<mem.size();){if(!mem[i]){++i;continue;}std::size_t start=i;while(i<mem.size()&&mem[i])++i;p.intervals.push_back(pack(narrow(start),narrow(i-start)));p.images.insert(p.images.end(),mem.begin()+start,mem.begin()+i);}
    return p;
}
} // namespace v5physical
