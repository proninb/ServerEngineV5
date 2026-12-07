#pragma once
#include "model.hpp"
#include <numeric>
#include <memory>
namespace v5index {
using namespace v5lab;
struct Interval { id first{}, count{}; }; // 1-based logical WHERE or 0-based rule ordinal, as documented by owner
inline void increment(id& n){n=narrow(std::size_t(n)+1);}
inline void prefix(std::vector<id>& a){for(std::size_t i=1;i<a.size();++i)a[i]=narrow(std::size_t(a[i])+a[i-1]);}
// All indexes expose the same ordered callback API; no temporary query vectors.
struct Csr {
    Index index;
    explicit Csr(const Structural& m):index(m){}
    template<class F>void object(id o,F&& f)const{for(auto w:index.object(o))f(w);}
    template<class F>void file(id o,F&& f)const{for(auto w:index.file(o))f(w);}
    std::size_t storage()const{return index.storage();}
    std::size_t direct_runs()const{return 0;}
    std::size_t fallback_runs()const{return 0;}
};
// Adaptive per-key range encoding, derived from logical traversal. Two words
// per interval or one per ordinal, whichever is smaller. Does not solve O(L) build.
struct RangeColumns {
    std::vector<id> offsets, words;
    std::vector<std::uint8_t> ranged;
    struct Count {id n{}, intervals{}, last{};};
    static void count(Count& c,id w){increment(c.n);if(!c.last||w!=c.last+1)increment(c.intervals);c.last=w;}
    void allocate(const std::vector<Count>& counts){
        offsets.resize(counts.size()+1);ranged.resize(counts.size());
        for(std::size_t i=0;i<counts.size();++i){const auto& c=counts[i];ranged[i]=std::size_t(c.intervals)*2<c.n;offsets[i+1]=narrow(ranged[i]?std::size_t(c.intervals)*2:c.n);}
        prefix(offsets);words.resize(offsets.back());
    }
    void append(id key,id w,std::vector<id>& cursor,std::vector<id>& last){
        auto i=key-1;auto& p=cursor[i];
        if(!ranged[i])words[p++]=w;
        else if(last[i]&&w==last[i]+1)++words[p-1];
        else{words[p++]=w;words[p++]=1;}
        last[i]=w;
    }
    template<class F>void visit(id k,F&& f)const{require(k&&k<offsets.size(),"range key");auto i=k-1;auto end=offsets[i+1];if(ranged[i]){for(id p=offsets[i];p<end;p+=2)for(id j=0;j<words[p+1];++j)f(words[p]+j);}else for(id p=offsets[i];p<end;++p)f(words[p]);}
    std::size_t storage()const{return bytes(offsets)+bytes(words)+bytes(ranged);}
};
struct RangeIndex {
    RangeColumns objects,files;
    explicit RangeIndex(const Structural& m){
        std::vector<RangeColumns::Count> oc(m.objects.size()),fc(m.files);
        m.visit([&](id w,Link l){RangeColumns::count(oc[l.source.object-1],w);if(l.target.object!=l.source.object)RangeColumns::count(oc[l.target.object-1],w);RangeColumns::count(fc[l.file-1],w);});
        objects.allocate(oc);files.allocate(fc);
        auto a=objects.offsets,b=files.offsets;std::vector<id> al(oc.size()),bl(fc.size());
        m.visit([&](id w,Link l){objects.append(l.source.object,w,a,al);if(l.source.object!=l.target.object)objects.append(l.target.object,w,a,al);files.append(l.file,w,b,bl);});
        for(std::size_t i=0;i<oc.size();++i)require(a[i]==objects.offsets[i+1],"range fill");
        for(std::size_t i=0;i<fc.size();++i)require(b[i]==files.offsets[i+1],"range fill");
    }
    template<class F>void object(id o,F&& f)const{objects.visit(o,f);}
    template<class F>void file(id o,F&& f)const{files.visit(o,f);}
    std::size_t storage()const{return objects.storage()+files.storage();}
    std::size_t direct_runs()const{return 0;}
    std::size_t fallback_runs()const{return 0;}
};
struct Selector { id key{}, first{}, count{}; }; // selected rule intervals; key = object or file
struct Plan { id first{}, fixed_count{}, file_count{}; };
struct Descriptor { id run{}, selector{}; }; // max_id selector: all effective rules in target domain
struct DirectColumns {
    std::vector<id> offsets, handles, structural_offsets;
    std::vector<Descriptor> descriptors;
    explicit DirectColumns(std::size_t n):offsets(n+1),structural_offsets(n+1){}
    void allocate(){prefix(offsets);prefix(structural_offsets);handles.resize(offsets.back());descriptors.resize(structural_offsets.back());}
    std::size_t storage()const{return bytes(offsets)+bytes(handles)+bytes(structural_offsets)+bytes(descriptors);}
};
// Owns index data, borrows immutable model. Model must outlive index. No mutation
// of model or of logical WHERE. Direct path is for declarative representation.
struct RuleIndex {
    const Structural& model;
    DirectColumns objects, files;
    std::vector<Selector> selectors;
    std::vector<Interval> intervals;
    std::size_t direct{},fallback{};
    std::unique_ptr<Index> all_dense;
    explicit RuleIndex(const Structural& m):model(m),objects(0),files(0){
        require(m.mode==Structural::Mode::declarative,"RuleIndex requires declarative model");
        if(std::none_of(m.runs.begin(),m.runs.end(),[](auto r){return r.root!=0;})){
            all_dense=std::make_unique<Index>(m);return;
        }
        objects=DirectColumns(m.objects.size());files=DirectColumns(m.files);
        // Prepare selector plans once per used repeated Type. No per-instance
        // rule expansion on the direct path. Temporary build columns released.
        std::vector<Plan> plans(m.types.size());std::vector<std::uint8_t> built(m.types.size()),use(m.runs.size());
        std::vector<std::size_t> volume(m.types.size()),nr(m.types.size());
        for(auto r:m.runs)if(r.root){auto t=m.objects[r.root-1].type-1;volume[t]+=r.count;++nr[t];}
        for(std::size_t i=0;i<m.types.size();++i)if(nr[i]){
            auto t=m.types[i];std::map<id,std::vector<Interval>> fixed,producers;
            auto add=[](auto& map,id key,id ordinal){auto& v=map[key];if(!v.empty()&&v.back().first+v.back().count==ordinal)++v.back().count;else v.push_back({ordinal,1});};
            for(id j=0;j<t.count;++j){auto r=m.definitions[t.first+j];if(r.source_root)add(fixed,r.source_root,j);add(producers,r.file,j);}
            std::size_t sc=fixed.size()+producers.size(),ic=0;for(const auto& [k,v]:fixed)ic+=v.size();for(const auto& [k,v]:producers)ic+=v.size();
            // Compare shared plan plus per-domain descriptors against a lower
            // bound of 2 handles per effective link. Conservative reject.
            if(sc*sizeof(Selector)+ic*sizeof(Interval)+(sc+1)*nr[i]*sizeof(Descriptor)>=volume[i]*2*sizeof(id))continue;
            auto& p=plans[i];p={narrow(selectors.size()),narrow(fixed.size()),narrow(producers.size())};built[i]=1;
            auto emit=[&](auto& map){for(const auto& [k,v]:map){selectors.push_back({k,narrow(intervals.size()),narrow(v.size())});narrow(intervals.size()+v.size());intervals.insert(intervals.end(),v.begin(),v.end());}};emit(fixed);emit(producers);
        }
        for(std::size_t i=0;i<m.runs.size();++i)if(auto r=m.runs[i];r.root){auto t=m.objects[r.root-1].type-1;auto p=plans[t];use[i]=built[t]&&(std::size_t(p.fixed_count)+p.file_count+1)*sizeof(Descriptor)<std::size_t(r.count)*2*sizeof(id);if(use[i])++direct;else ++fallback;}
        // Iterate dense/fallback links and structural descriptors in logical order.
        // Fallback includes overrides and small/high-cardinality structural runs.
        auto traverse=[&](auto dense_emit,auto desc_emit){for(std::size_t i=0;i<m.runs.size();++i){const auto& r=m.runs[i];
            if(!r.root){for(id j=0;j<r.count;++j)dense_emit(r.first+j+1,m.dense[r.base+j]);continue;}
            if(!use[i]){auto ex=std::span<const id>(m.skips).subspan(r.skip_first,r.skip_count);std::size_t e=0;id k=0;for(id j=0;j<r.count;++k){if(e<ex.size()&&ex[e]==k){++e;continue;}dense_emit(r.first+j+1,bind(m.definitions[r.base+k],r.root));++j;}continue;}
            const auto p=plans[m.objects[r.root-1].type-1];id ri=narrow(i);desc_emit(objects,r.root,Descriptor{ri,max_id});
            for(id j=0;j<p.fixed_count;++j){id s=p.first+j;auto key=selectors[s].key;if(key!=r.root)desc_emit(objects,key,Descriptor{ri,s});}
            for(id j=0;j<p.file_count;++j){id s=p.first+p.fixed_count+j;desc_emit(files,selectors[s].key,Descriptor{ri,s});}
        }};
        traverse([&](id,Link l){increment(objects.offsets[l.source.object]);if(l.source.object!=l.target.object)increment(objects.offsets[l.target.object]);increment(files.offsets[l.file]);},[](DirectColumns& c,id key,Descriptor){increment(c.structural_offsets[key]);});
        objects.allocate();files.allocate();auto oc=objects.offsets,fc=files.offsets,os=objects.structural_offsets,fs=files.structural_offsets;
        traverse([&](id w,Link l){objects.handles[oc[l.source.object-1]++]=w;if(l.source.object!=l.target.object)objects.handles[oc[l.target.object-1]++]=w;files.handles[fc[l.file-1]++]=w;},[&](DirectColumns& c,id key,Descriptor d){auto& cur=&c==&objects?os:fs;c.descriptors[cur[key-1]++]=d;});
        auto check=[](const auto& c,const auto& a,const auto& b){for(std::size_t i=0;i+1<a.size();++i)require(a[i]==c.offsets[i+1]&&b[i]==c.structural_offsets[i+1],"direct fill");};check(objects,oc,os);check(files,fc,fs);
    }
    template<class F>void emit(Descriptor d,F& f)const{
        const auto& r=model.runs[d.run];
        if(d.selector==max_id){for(id j=0;j<r.count;++j)f(r.first+j+1);return;}
        const auto s=selectors[d.selector];auto ex=std::span<const id>(model.skips).subspan(r.skip_first,r.skip_count);std::size_t e=0;
        for(auto a:std::span<const Interval>(intervals).subspan(s.first,s.count)){
            // rank = ordinal minus excluded preceding ordinals. Intersect with
            // sorted exceptions without resolving or decoding individual Links.
            id pos=a.first,end=a.first+a.count;
            while(e<ex.size()&&ex[e]<pos)++e;
            while(e<ex.size()&&ex[e]<end){id stop=ex[e];for(;pos<stop;++pos)f(r.first+pos-static_cast<id>(e)+1);pos=stop+1;++e;}
            for(;pos<end;++pos)f(r.first+pos-static_cast<id>(e)+1);
        }
    }
    template<class F>void visit(const DirectColumns& c,id k,F&& f)const{
        require(k&&k<c.offsets.size(),"direct key");id p=c.offsets[k-1],end=c.offsets[k];
        for(id i=c.structural_offsets[k-1];i<c.structural_offsets[k];++i){auto d=c.descriptors[i];const id first=model.runs[d.run].first+1;while(p<end&&c.handles[p]<first)f(c.handles[p++]);emit(d,f);}
        while(p<end)f(c.handles[p++]);
    }
    template<class F>void object(id o,F&& f)const{if(all_dense){for(auto w:all_dense->object(o))f(w);}else visit(objects,o,f);}
    template<class F>void file(id o,F&& f)const{if(all_dense){for(auto w:all_dense->file(o))f(w);}else visit(files,o,f);}
    std::size_t storage()const{return (all_dense?all_dense->storage():objects.storage()+files.storage())+bytes(selectors)+bytes(intervals);}
    std::size_t direct_runs()const{return direct;}
    std::size_t fallback_runs()const{return fallback;}
};
} // namespace v5index
