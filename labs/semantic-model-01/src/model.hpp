#pragma once
#include <algorithm>
#include <cstdint>
#include <limits>
#include <map>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <type_traits>
#include <vector>

namespace v5lab {
using id = std::uint32_t;
constexpr id max_id = std::numeric_limits<id>::max();
inline id narrow(std::size_t n) { if(n >= max_id) throw std::overflow_error("32-bit logical domain"); return static_cast<id>(n); }
inline void require(bool ok, const char* msg) { if(!ok) throw std::invalid_argument(msg); }
struct Endpoint { id object{}, path{}; bool operator==(const Endpoint&) const = default; };
struct Link { Endpoint source, target; id file{}; bool operator==(const Link&) const = default; };
// Root zero means current domain object; nonzero is a fixed, explicit object WHO.
struct Rule { id source_root{}, source_path{}, target_path{}, file{}; bool operator==(const Rule&) const = default; };
struct Type { id who{}, first{}, count{}; };
struct Object { id who{}, type{}; }; // object WHERE = vector index + 1; type = WHERE
struct Input { std::vector<Type> types; std::vector<Rule> rules; std::vector<Object> objects; std::vector<Link> explicit_links; id files{}; };
inline std::size_t bytes(const auto& v) { return v.capacity()*sizeof(typename std::remove_cvref_t<decltype(v)>::value_type); }
inline bool valid_object(const Input& in,id w) { return w && w<=in.objects.size(); }
inline std::span<const Rule> rules_for(const Input& in,id object) {
    const auto& t=in.types.at(in.objects.at(object-1).type-1);
    return std::span<const Rule>(in.rules).subspan(t.first,t.count);
}
inline Link bind(const Rule& r,id o) { return {{r.source_root?r.source_root:o,r.source_path},{o,r.target_path},r.file}; }
// Fixture contract: explicit links first in input order, then effective defaults in
// object WHERE / rule order. Explicit target suppresses matching default, not C++ assignment.
// WHO differs from WHERE; endpoints here use WHERE and opaque resolved path IDs.
// No parser, actual ABI, or V4 compatibility claim.
struct Prepared {
    const Input& in;
    std::vector<id> offsets, excluded, uses;
    explicit Prepared(const Input& input):in(input) {
        narrow(in.types.size()); narrow(in.objects.size()); narrow(in.rules.size()); narrow(in.explicit_links.size());
        std::vector<id> ids; ids.reserve(in.objects.size()+in.types.size());
        std::size_t end=0;
        for(auto t:in.types) {
            require(t.who && t.first==end && t.count<=in.rules.size()-end,"type range");
            ids.push_back(t.who); end+=t.count;
            id previous=0;
            for(auto r:std::span<const Rule>(in.rules).subspan(t.first,t.count)) {
                require(r.target_path>previous && r.source_path && r.file && r.file<=in.files,"rule order/path/file");
                require(!r.source_root || valid_object(in,r.source_root),"rule source root"); previous=r.target_path;
            }
        }
        require(end==in.rules.size(),"unowned rule");
        uses.resize(in.types.size());
        for(auto o:in.objects) { require(o.who && o.type && o.type<=in.types.size(),"object/type"); ids.push_back(o.who); ++uses[o.type-1]; }
        std::sort(ids.begin(),ids.end()); require(std::adjacent_find(ids.begin(),ids.end())==ids.end(),"duplicate WHO");
        std::vector<std::pair<id,id>> targets; targets.reserve(in.explicit_links.size());
        for(auto l:in.explicit_links) {
            require(valid_object(in,l.source.object)&&valid_object(in,l.target.object)&&l.source.path&&l.target.path&&l.file&&l.file<=in.files,"explicit link");
            targets.emplace_back(l.target.object,l.target.path);
        }
        std::sort(targets.begin(),targets.end()); require(std::adjacent_find(targets.begin(),targets.end())==targets.end(),"duplicate explicit target");
        offsets.resize(in.objects.size()+1);
        for(auto [o,p]:targets) {
            auto r=rules_for(in,o); auto it=std::lower_bound(r.begin(),r.end(),p,[](Rule a,id x){return a.target_path<x;});
            if(it!=r.end()&&it->target_path==p) {excluded.push_back(narrow(it-r.begin())); ++offsets[o];}
        }
        for(std::size_t i=1;i<offsets.size();++i) offsets[i]=narrow(std::size_t(offsets[i])+offsets[i-1]);
        std::size_t total=in.explicit_links.size();
        for(std::size_t i=0;i<in.objects.size();++i) { total+=rules_for(in,narrow(i+1)).size()-(offsets[i+1]-offsets[i]); narrow(total); }
    }
    std::span<const id> exclusions(id o) const {return std::span<const id>(excluded).subspan(offsets[o-1],offsets[o]-offsets[o-1]);}
};
// Common immutable nominal type/object columns and declared rules.
// File IDs are provenance associations.
struct ModelBase {
    std::vector<Type> types;
    std::vector<Rule> definitions;
    std::vector<Object> objects;
    std::vector<std::pair<id,id>> who_index;
    id files{};
    explicit ModelBase(const Input& in):types(in.types),definitions(in.rules),objects(in.objects),files(in.files) {
        who_index.reserve(objects.size());
        for(std::size_t i=0;i<objects.size();++i) who_index.emplace_back(objects[i].who,narrow(i+1));
        std::sort(who_index.begin(),who_index.end());
    }
    id find_object(id who) const {auto it=std::lower_bound(who_index.begin(),who_index.end(),std::pair{who,id{0}});return it!=who_index.end()&&it->first==who?it->second:0;}
    std::size_t metadata_bytes() const {return bytes(types)+bytes(definitions)+bytes(objects)+bytes(who_index);}
};
struct Dense:ModelBase {
    std::vector<Link> links;
    explicit Dense(const Prepared& p):ModelBase(p.in) {
        // Common resolved input and exclusions, no hash/tree lookup per Link.
        std::size_t n=p.in.explicit_links.size(); for(std::size_t i=0;i<objects.size();++i) n+=rules_for(p.in,narrow(i+1)).size()-p.exclusions(narrow(i+1)).size();
        links.reserve(n); links.insert(links.end(),p.in.explicit_links.begin(),p.in.explicit_links.end());
        for(std::size_t i=0;i<objects.size();++i) {id o=narrow(i+1);auto rules=rules_for(p.in,o);auto ex=p.exclusions(o);std::size_t e=0;for(std::size_t j=0;j<rules.size();++j){if(e<ex.size()&&ex[e]==j){++e;continue;}links.push_back(bind(rules[j],o));}}
        require(links.size()==n,"dense oracle count");
    }
    std::size_t size()const{return links.size();}
    Link at(id where)const{require(where&&where<=size(),"link WHERE");return links[where-1];}
    template<class F> void visit(F&& f)const{for(std::size_t i=0;i<links.size();++i)f(narrow(i+1),links[i]);}
    std::size_t storage()const{return metadata_bytes()+bytes(links);}
    std::size_t relation_bytes()const{return bytes(links);}
};
struct Range {id first{},count{},base{},root{},skip_first{},skip_count{};}; // zero first = logical zero-based; root zero = dense
struct Structural:ModelBase {
    enum class Mode{exact,declarative};
    Mode mode;
    std::vector<Link> dense;
    std::vector<Rule> recipes;
    std::vector<Range> runs;
    std::vector<id> skips,directory;
    id logical{};
    explicit Structural(const Prepared& p,Mode m):ModelBase(p.in),mode(m) {
        // No sharing attempt for nominal Types with only one object. Dense runs
        // coalesce. Repeated nominal types use exact (type, exclusions) keys.
        std::map<std::pair<id,std::vector<id>>,id> cache;
        std::size_t dense_count=p.in.explicit_links.size();
        for(std::size_t i=0;i<objects.size();++i)if(p.uses[objects[i].type-1]==1)dense_count+=rules_for(p.in,narrow(i+1)).size()-p.exclusions(narrow(i+1)).size();
        dense.reserve(dense_count);
        dense.insert(dense.end(),p.in.explicit_links.begin(),p.in.explicit_links.end());
        if(!dense.empty())add_dense(0,narrow(dense.size()));
        for(std::size_t i=0;i<objects.size();++i) {
            id o=narrow(i+1),t=objects[i].type; auto rules=rules_for(p.in,o); auto ex=p.exclusions(o); id n=narrow(rules.size()-ex.size());
            if(!n)continue;
            if(p.uses[t-1]==1) {
                id base=narrow(dense.size()); std::size_t e=0;
                for(std::size_t j=0;j<rules.size();++j) {if(e<ex.size()&&ex[e]==j){++e;continue;} dense.push_back(bind(rules[j],o));}
                add_dense(base,n); continue;
            }
            id base=0,sfirst=0,scount=0;
            if(mode==Mode::exact) {
                auto key=std::pair{t,std::vector<id>(ex.begin(),ex.end())};
                auto [it,inserted]=cache.try_emplace(std::move(key),narrow(recipes.size())); base=it->second;
                if(inserted){narrow(recipes.size()+n);std::size_t e=0;for(std::size_t j=0;j<rules.size();++j){if(e<ex.size()&&ex[e]==j){++e;continue;}recipes.push_back(rules[j]);}}
            }else{
                base=types[t-1].first;
                sfirst=narrow(skips.size());scount=narrow(ex.size());narrow(skips.size()+ex.size());skips.insert(skips.end(),ex.begin(),ex.end());
            }
            runs.push_back({logical,n,base,o,sfirst,scount});logical=narrow(std::size_t(logical)+n);
        }
        if(logical && !(runs.size()==1 && !runs[0].root)){directory.resize((std::size_t(logical)+255)/256);std::size_t r=0;for(std::size_t i=0;i<directory.size();++i){while(i*256>=std::size_t(runs[r].first)+runs[r].count)++r;directory[i]=narrow(r);}}
    }
    void add_dense(id base,id n){if(!runs.empty()&&!runs.back().root&&std::size_t(runs.back().base)+runs.back().count==base)runs.back().count=narrow(std::size_t(runs.back().count)+n);else runs.push_back({logical,n,base,0,0,0});logical=narrow(std::size_t(logical)+n);}
    std::size_t size()const{return logical;}
    Link decode(const Range& r,id i)const{
        if(!r.root)return dense[r.base+i];
        if(mode==Mode::declarative){ // rank/unrank: sorted omitted rule ordinals
            auto ex=std::span<const id>(skips).subspan(r.skip_first,r.skip_count);
            for(auto e:ex){if(e>i)break;++i;}
        }
        return bind((mode==Mode::exact?recipes:definitions)[r.base+i],r.root);
    }
    Link at(id where)const{require(where&&where<=size(),"link WHERE");id i=where-1;if(directory.empty())return dense[i];std::size_t r=directory[i/256];while(i>=std::size_t(runs[r].first)+runs[r].count)++r;return decode(runs[r],i-runs[r].first);}
    template<class F>void visit(F&& f)const{
        for(auto r:runs){
            if(!r.root||mode==Mode::exact){for(id j=0;j<r.count;++j)f(r.first+j+1,decode(r,j));}
            else{auto ex=std::span<const id>(skips).subspan(r.skip_first,r.skip_count);std::size_t e=0;id j=0,k=0;while(j<r.count){if(e<ex.size()&&ex[e]==k){++e;++k;continue;}f(r.first+j+1,bind(definitions[r.base+k],r.root));++k;++j;}}
        }
    }
    template<class D,class S>void visit_groups(D&& d,S&& s)const{for(auto r:runs){if(!r.root)d(r.first+1,std::span<const Link>(dense).subspan(r.base,r.count));else s(r.first+1,r.root,std::span<const Rule>(mode==Mode::exact?recipes:definitions).subspan(r.base,std::size_t(r.count)+r.skip_count),std::span<const id>(skips).subspan(r.skip_first,r.skip_count));}}
    std::size_t relation_bytes()const{return bytes(dense)+bytes(recipes)+bytes(runs)+bytes(skips)+bytes(directory);}
    std::size_t storage()const{return metadata_bytes()+relation_bytes();}
};
// Same eager bidirectional indexes in all arms, charged separately. One incidence
// for same-object endpoints. No index is built unless requested. CSR is an oracle
// query baseline, NOT the proposed final structural index.
struct Index {
    std::vector<id> offsets,incidents,file_offsets,contributions;
    template<class M>explicit Index(const M& m){
        offsets.resize(m.objects.size()+1);file_offsets.resize(std::size_t(m.files)+1);
        auto inc=[](id& x){x=narrow(std::size_t(x)+1);};
        m.visit([&](id,Link l){inc(offsets[l.source.object]);if(l.target.object!=l.source.object)inc(offsets[l.target.object]);inc(file_offsets[l.file]);});
        auto prefix=[](auto& v){for(std::size_t i=1;i<v.size();++i)v[i]=narrow(std::size_t(v[i])+v[i-1]);};prefix(offsets);prefix(file_offsets);
        incidents.resize(offsets.back());contributions.resize(file_offsets.back());auto cursor=offsets;auto fc=file_offsets;
        m.visit([&](id w,Link l){incidents[cursor[l.source.object-1]++]=w;if(l.target.object!=l.source.object)incidents[cursor[l.target.object-1]++]=w;contributions[fc[l.file-1]++]=w;});
    }
    std::span<const id> object(id o)const{require(o&&o<offsets.size(),"object query");return std::span<const id>(incidents).subspan(offsets[o-1],offsets[o]-offsets[o-1]);}
    std::span<const id> file(id f)const{require(f&&f<file_offsets.size(),"file query");return std::span<const id>(contributions).subspan(file_offsets[f-1],file_offsets[f]-file_offsets[f-1]);}
    std::size_t storage()const{return bytes(offsets)+bytes(incidents)+bytes(file_offsets)+bytes(contributions);}
};
} // namespace v5lab
