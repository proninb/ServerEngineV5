#include "fixture.hpp"
#include "index.hpp"
#include <iostream>
#include <random>
using namespace v5index;
void check(bool b){if(!b)throw std::runtime_error("test assertion");}
template<class F>void rejects(F f){bool rejected=false;try{f();}catch(const std::invalid_argument&){rejected=true;}check(rejected);}
std::pair<std::size_t,std::size_t> compare(const Input& in){
    Prepared p(in);Dense oracle(p);Structural m(p,Structural::Mode::declarative);Csr csr(m);RangeIndex range(m);RuleIndex rule(m);
    std::vector<std::vector<id>> o(in.objects.size()),f(in.files);
    oracle.visit([&](id w,Link l){o[l.source.object-1].push_back(w);if(l.target.object!=l.source.object)o[l.target.object-1].push_back(w);f[l.file-1].push_back(w);});
    auto verify=[&](const auto& idx){for(std::size_t i=0;i<o.size();++i){std::vector<id> v;idx.object(narrow(i+1),[&](id w){v.push_back(w);});check(v==o[i]);}for(std::size_t i=0;i<f.size();++i){std::vector<id> v;idx.file(narrow(i+1),[&](id w){v.push_back(w);});check(v==f[i]);}rejects([&]{idx.object(0,[](id){});});rejects([&]{idx.file(narrow(f.size()+1),[](id){});});};verify(csr);verify(range);verify(rule);return {rule.direct_runs(),rule.fallback_runs()};
}
Input random_case(unsigned seed){
    std::mt19937 rng(seed);Input in;in.files=1+rng()%23;id n=1+rng()%48,nt=1+rng()%n;
    for(id t=0;t<nt;++t){id w=rng()%73;in.types.push_back({t+1,narrow(in.rules.size()),w});for(id j=0;j<w;++j)in.rules.push_back({rng()%3?0u:static_cast<id>(1+rng()%n),j+1,j+1,static_cast<id>(1+rng()%in.files)});}
    for(id i=0;i<n;++i)in.objects.push_back({nt+i+1,static_cast<id>(1+rng()%nt)});
    for(id i=1;i<=n;++i){auto rules=rules_for(in,i);unsigned chance=rng()%101;for(auto r:rules)if(rng()%100<chance)in.explicit_links.push_back({{static_cast<id>(1+rng()%n),1},{i,r.target_path},static_cast<id>(1+rng()%in.files)});if(rng()%3==0)in.explicit_links.push_back({{i,999},{i,1000},1});}std::shuffle(in.explicit_links.begin(),in.explicit_links.end(),rng);return in;
}
int main(){try{unsigned cases=0;std::size_t direct=0,fallback=0;auto run=[&](const Input& in){auto [a,b]=compare(in);direct+=a;fallback+=b;++cases;};run({});for(auto kind:{"unique","repeated","mixed","exceptions"})for(id n:{1u,7u,47u})for(id w:{1u,7u,33u,400u})run(fixture(kind,n,w));for(unsigned i=0;i<160;++i)run(random_case(i));
    // Entire rule suppressed, all-self and fixed-root self dedup, empty producer
    // keys, and a shared type with high selector cardinality forcing fallback.
    Input in;in.files=5;in.types={{1,0,4}};in.rules={{1,1,1,1},{2,2,2,2},{0,3,3,2},{1,4,4,3}};in.objects={{10,1},{11,1},{12,1}};for(id j=1;j<=4;++j)in.explicit_links.push_back({{2,1},{1,j},4});run(in);
    in=fixture("repeated",64,400);in.files=400;for(auto& r:in.rules){r.file=r.target_path;r.source_root=r.target_path%64+1;}auto [a,b]=compare(in);check(a==0&&b>0);++cases;fallback+=b;
    in=fixture("repeated",64,400);for(auto& r:in.rules){r.source_root=1;r.file=1;}run(in);check(direct>0&&fallback>0);
    Prepared p(in);Structural exact(p,Structural::Mode::exact);rejects([&]{RuleIndex bad(exact);});
    std::cout<<"STRUCTURAL_INDEX_CONTRACT_PASS "<<cases<<" cases; direct="<<direct<<" fallback="<<fallback<<"; exact-mode rejection PASS\n";return 0;
}catch(const std::exception& e){std::cerr<<"TEST_FAILED "<<e.what()<<'\n';return 1;}}
