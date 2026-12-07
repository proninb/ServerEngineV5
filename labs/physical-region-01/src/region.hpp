#pragma once
#include "memory.hpp"
namespace v5region {
using namespace v5mem;
// Fixed, page-aligned whole-object regions, independent of worker count.
// Trusted compiler output only: checksum detects accidental damage, not authenticity.
constexpr word region_magic=0x5635524547494f4eull;
constexpr std::size_t region_header=18, region_words=3;
struct Meta {id begin=0,end=0,first=0,count=0,domains_first=0,domains_count=0;std::size_t suffix_begin=0,suffix_end=0,explicit_count=0;};
struct ShapePlan {id grain=0;std::vector<Meta> regions;std::vector<id> recipe_starts,recipe_types;std::size_t recipes=0,domains=0,skips=0,direct=0;};
inline ShapePlan shape_plan(const Structural& m,const Layout& l,std::size_t explicit_count){
    require(m.mode==Structural::Mode::declarative&&m.objects.size()==l.objects&&explicit_count<=m.dense.size(),"region semantic shape");
    ShapePlan p;p.grain=page_size()/std::gcd(page_size(),l.stride);p.direct=m.dense.size();p.regions.resize((word(l.objects)+p.grain-1)/p.grain);p.recipe_starts.assign(m.types.size(),max_id);
    // Only the explicit prefix is unordered. The validated Structural constructor
    // emits dense defaults in target-object order. Binary search that suffix;
    // no full scan or materialized per-link partition array.
    auto suffix=m.dense.begin()+static_cast<std::ptrdiff_t>(explicit_count);
    for(std::size_t i=0;i<p.regions.size();++i){auto& r=p.regions[i];r.begin=bound(word(i)*p.grain);r.end=static_cast<id>((std::min)(word(l.objects),word(r.begin)+p.grain));
        r.suffix_begin=static_cast<std::size_t>(std::lower_bound(suffix,m.dense.end(),r.begin+1,[](const Link& x,id o){return x.target.object<o;})-m.dense.begin());
        r.suffix_end=static_cast<std::size_t>(std::lower_bound(suffix,m.dense.end(),r.end+1,[](const Link& x,id o){return x.target.object<o;})-m.dense.begin());}
    for(std::size_t i=0;i<explicit_count;++i){const auto o=m.dense[i].target.object;require(o&&o<=l.objects,"explicit root");++p.regions[(o-1)/p.grain].explicit_count;}
    std::size_t at=0;for(auto& r:p.regions){r.first=narrow(at);r.count=narrow(r.explicit_count+r.suffix_end-r.suffix_begin);at+=r.count;}require(at==p.direct,"dense coverage");
    for(const auto& run:m.runs)if(run.root){id t=m.objects[run.root-1].type-1;auto& start=p.recipe_starts[t];if(start==max_id){start=narrow(p.recipes);p.recipes+=m.types[t].count;p.recipe_types.push_back(t);}p.domains+=3;p.skips+=run.skip_count;p.regions[(run.root-1)/p.grain].domains_count+=3;}
    at=0;for(auto& r:p.regions){r.domains_first=narrow(at);at+=r.domains_count;}require(at==p.domains,"domain coverage");narrow(p.recipes);narrow(p.skips);narrow(p.domains);return p;
}
struct Artifact {std::unique_ptr<word[]> data;std::size_t size=0;std::span<word> writable(){return {data.get(),size};}std::span<const word> words()const{return {data.get(),size};}};
// The final artifact is the only physical record allocation. No Plan/direct
// vector, per-worker record vector, or subsequent full encoding copy.
inline Artifact emit(const Structural& m,const Layout& l,std::size_t explicit_count,const ShapePlan& p){
    std::size_t n=region_header+p.regions.size()*region_words+p.direct+p.recipes+p.domains+p.skips+1;
    Artifact a{std::make_unique_for_overwrite<word[]>(n),n};auto b=a.writable();const std::array<word,region_header> h{region_magic,1,generation,base,l.objects,l.slots,l.stride,l.total,m.size(),page_size(),p.grain,p.regions.size(),p.direct,p.recipes,p.domains,p.skips,l.native_ref,0};std::copy(h.begin(),h.end(),b.begin());
    auto directory=b.subspan(region_header,p.regions.size()*region_words);std::size_t at=region_header+directory.size();auto direct=b.subspan(at,p.direct);at+=p.direct;auto recipes=b.subspan(at,p.recipes);at+=p.recipes;auto domains=b.subspan(at,p.domains);at+=p.domains;auto skips=b.subspan(at,p.skips);at+=p.skips;require(at+1==n,"emit extent");
    std::vector<id> cursor;cursor.reserve(p.regions.size());for(std::size_t i=0;i<p.regions.size();++i){const auto& r=p.regions[i];directory[3*i]=pack(r.begin,r.end);directory[3*i+1]=pack(r.first,r.count);directory[3*i+2]=pack(r.domains_first,r.domains_count);cursor.push_back(r.first);}
    auto bind_link=[&](const Link& x){return pack(l.value(x.source.object,x.source.path),l.target(x.target.object,x.target.path));};
    for(std::size_t i=0;i<explicit_count;++i){const auto& x=m.dense[i];auto lane=(x.target.object-1)/p.grain;direct[cursor[lane]++]=bind_link(x);}
    for(std::size_t i=0;i<p.regions.size();++i){const auto& r=p.regions[i];require(cursor[i]==r.first+r.explicit_count,"explicit count");for(std::size_t j=r.suffix_begin;j<r.suffix_end;++j)direct[cursor[i]++]=bind_link(m.dense[j]);require(cursor[i]==r.first+r.count,"direct count");}
    for(id t:p.recipe_types){const auto& type=m.types[t];id pos=p.recipe_starts[t];for(auto r:std::span<const Rule>(m.definitions).subspan(type.first,type.count)){const id src=r.source_root?(fixed_bit|l.value(r.source_root,r.source_path)):l.value(1,r.source_path);recipes[pos++]=pack(src,l.target(1,r.target_path));}}
    std::size_t d=0,s=0;for(const auto& run:m.runs)if(run.root){const id t=m.objects[run.root-1].type-1;domains[d++]=pack(l.root(run.root),p.recipe_starts[t]);domains[d++]=pack(m.types[t].count,narrow(s));domains[d++]=run.skip_count;for(id x:std::span<const id>(m.skips).subspan(run.skip_first,run.skip_count))skips[s++]=x;}require(d==p.domains&&s==p.skips,"domain emit count");return a;
}
inline void seal(Artifact& a){auto b=a.writable();b.back()=hash_words(b.first(b.size()-1));}
struct RegionView {std::span<const word> directory;View physical;id grain;};
inline RegionView open_region(std::span<const word> b,const Layout& l,word gen=generation){
    require(b.size()>=region_header+1,"region header extent");id grain=page_size()/std::gcd(page_size(),l.stride);
    require(b[0]==region_magic&&b[1]==1&&b[2]==gen&&b[3]==base&&b[4]==l.objects&&b[5]==l.slots&&b[6]==l.stride&&b[7]==l.total&&b[9]==page_size()&&b[10]==grain&&b[11]==(word(l.objects)+grain-1)/grain&&b[16]==l.native_ref&&b[17]==0,"region header compatibility");
    require(b.back()==hash_words(b.first(b.size()-1)),"region integrity");std::size_t at=region_header;auto section=[&](word n){require(n<=b.size()-1-at,"region section extent");auto s=b.subspan(at,static_cast<std::size_t>(n));at+=s.size();return s;};auto directory=section(b[11]*region_words);View v{section(b[12]),section(b[13]),section(b[14]),section(b[15]),b[8]};require(at==b.size()-1&&v.domains.size()%3==0&&v.logical<=word(l.objects)*l.slots,"region section shape");
    for(auto x:v.recipes){id s=low(x),t=high(x);require((s&fixed_bit)?l.value_offset(s&~fixed_bit):(s<l.stride&&l.value_offset(s)),"region recipe source");require(t<l.stride&&l.target_offset(t),"region recipe target");}
    word logical=v.direct.size();std::size_t direct_end=0,domain_end=0,skip_end=0;id last_root=0;bool first=true;
    for(std::size_t i=0;i<directory.size();i+=3){id begin=low(directory[i]),end=high(directory[i]);require(begin==word(i/3)*grain&&end==(std::min)(word(l.objects),word(begin)+grain)&&begin<end,"region ownership");id df=low(directory[i+1]),dn=high(directory[i+1]),bf=low(directory[i+2]),bn=high(directory[i+2]);require(df==direct_end&&dn<=v.direct.size()-direct_end&&bf==domain_end&&bn%3==0&&bn<=v.domains.size()-domain_end,"region directory coverage");
        const id lo=begin*l.stride,hi=end*l.stride;for(auto x:v.direct.subspan(df,dn))require(l.value_offset(low(x))&&l.target_offset(high(x))&&high(x)>=lo&&high(x)<hi,"direct region target");
        for(std::size_t j=bf;j<std::size_t(bf)+bn;j+=3){id root=low(v.domains[j]),start=high(v.domains[j]),n=low(v.domains[j+1]),s=high(v.domains[j+1]);word k=v.domains[j+2];require(root>=lo&&root<hi&&root%l.stride==0&&(first||root>last_root),"domain region root");first=false;last_root=root;require(n&&start<=v.recipes.size()&&n<=v.recipes.size()-start&&s==skip_end&&s<=v.skips.size()&&k<n&&k<=v.skips.size()-s,"domain region extent");word last=0;for(std::size_t x=0;x<k;++x){word q=v.skips[s+x];require(q<n&&(!x||q>last),"region skip order");last=q;}skip_end+=static_cast<std::size_t>(k);logical+=n-k;}
        direct_end+=dn;domain_end+=bn;
    }require(direct_end==v.direct.size()&&domain_end==v.domains.size()&&skip_end==v.skips.size()&&logical==v.logical,"region logical coverage");return {directory,v,grain};
}
inline unsigned lanes(const RegionView& v,unsigned requested){require(requested>=1&&requested<=32&&!v.directory.empty(),"region workers");return (std::min)(requested,static_cast<unsigned>(v.directory.size()/3));}
// Split at fixed region boundaries, not worker-dependent physical storage.
// Join is an execution barrier. No worker reads foreign mutable slots in the
// benchmark phase; only source addresses are computed. Local chain reads follow
// own region writes. Cross-region dependent operations must run after a barrier.
template<class F> void region_workers(const RegionView& v,unsigned requested,F&& f){unsigned n=lanes(v,requested);std::size_t count=v.directory.size()/3;std::vector<std::exception_ptr> errors(n);std::vector<std::jthread> threads;threads.reserve(n);auto work=[&](unsigned i){try{std::size_t begin=count*i/n,end=count*(i+1)/n;for(std::size_t j=begin;j<end;++j)f(j);}catch(...){errors[i]=std::current_exception();}};if(n==1)work(0);else{for(unsigned i=0;i<n;++i)threads.emplace_back(work,i);threads.clear();}for(auto& e:errors)if(e)std::rethrow_exception(e);}
inline void execute_region(const RegionView& v,const Layout& l,std::span<std::byte> mem,std::size_t j){const auto& p=v.physical;auto d=v.directory.subspan(j*3,3);id begin=low(d[0]),end=high(d[0]);
    for(id i=begin;i<end;++i){id r=i*l.stride;word o=word(i)+1;put(mem,r+l.stamp,o);put(mem,r+l.flags,0xA5);put(mem,r+l.cells,0x123400020001ull);put(mem,r+l.values,o*17+3);put(mem,r+l.values+(l.slots-2)*8,o*31+7);put(mem,r+l.native_ref,l.address(r+l.values));put(mem,r+l.payload,0xFEDCBA98);}
    for(word x:p.direct.subspan(low(d[1]),high(d[1])))put(mem,high(x),l.address(low(x)));
    std::size_t start=low(d[2]),stop=start+high(d[2]);for(std::size_t i=start;i<stop;i+=3){id r=low(p.domains[i]),s=high(p.domains[i]),n=low(p.domains[i+1]),k0=high(p.domains[i+1]);word k=p.domains[i+2];std::size_t e=0;for(id q=0;q<n;++q){if(e<k&&p.skips[k0+e]==q){++e;continue;}word x=p.recipes[s+q];id a=low(x);put(mem,r+high(x),l.address((a&fixed_bit)?(a&~fixed_bit):r+a));}}
    for(id i=begin;i<end;++i){id r=i*l.stride;word a=get(mem,r+l.refs);require(a>=base&&a-base<l.total&&l.value_offset(static_cast<id>(a-base)),"region alias source");put(mem,r+l.chain,a);}
}
inline void region_execute(const RegionView& v,const Layout& l,std::span<std::byte> mem,unsigned workers){require(mem.size()==l.total,"region destination extent");region_workers(v,workers,[&](std::size_t i){execute_region(v,l,mem,i);});}
} // namespace v5region
