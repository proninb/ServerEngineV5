#include "fixture.hpp"
#include <iostream>
#include <set>
using namespace v5lab;
void check(bool v){if(!v)throw std::runtime_error("test assertion");}
template<class F>void rejects(F f){bool failed=false;try{f();}catch(const std::invalid_argument&){failed=true;}check(failed);}
void compare(Input in) {
    Prepared p(in);Dense a(p);Structural b(p,Structural::Mode::exact),c(p,Structural::Mode::declarative);
    // Independent small-input oracle: no Prepared exclusion table used.
    std::vector<Link> expected=in.explicit_links;
    for(id o=1;o<=in.objects.size();++o)for(auto r:rules_for(in,o)){
        Link x{{r.source_root?r.source_root:o,r.source_path},{o,r.target_path},r.file};
        if(std::none_of(in.explicit_links.begin(),in.explicit_links.end(),[&](auto l){return l.target==x.target;}))expected.push_back(x);
    }
    check(expected==a.links);check(a.size()==b.size()&&b.size()==c.size());
    for(id w=1;w<=a.size();++w)check(a.at(w)==b.at(w)&&a.at(w)==c.at(w));
    for(auto* m:{&b,&c}){std::vector<Link> actual;m->visit([&](id w,Link l){check(w==actual.size()+1);actual.push_back(l);});check(actual==expected);actual.clear();m->visit_groups([&](id w,std::span<const Link> s){check(w==actual.size()+1);actual.insert(actual.end(),s.begin(),s.end());},[&](id w,id root,std::span<const Rule> r,std::span<const id> ex){check(w==actual.size()+1);for(std::size_t j=0;j<r.size();++j)if(!std::binary_search(ex.begin(),ex.end(),id(j)))actual.push_back(bind(r[j],root));});check(actual==expected);}
    Index x(a),y(b),z(c);check(x.offsets==y.offsets&&x.offsets==z.offsets);check(x.incidents==y.incidents&&x.incidents==z.incidents);check(x.contributions==y.contributions&&x.contributions==z.contributions);check(x.file_offsets==y.file_offsets&&x.file_offsets==z.file_offsets);
    for(id o=1;o<=in.objects.size();++o){check(a.find_object(in.objects[o-1].who)==o&&b.find_object(in.objects[o-1].who)==o);std::vector<id> truth;for(id w=1;w<=expected.size();++w)if(expected[w-1].source.object==o||expected[w-1].target.object==o)truth.push_back(w);check(std::ranges::equal(truth,x.object(o)));}
    for(id f=1;f<=in.files;++f){std::vector<id> truth;for(id w=1;w<=expected.size();++w)if(expected[w-1].file==f)truth.push_back(w);check(std::ranges::equal(truth,z.file(f)));}
    rejects([&]{a.at(0);});rejects([&]{b.at(narrow(b.size()+1));});rejects([&]{c.at(0);});
}
int main(){try{
    compare({});for(auto kind:{"unique","repeated","mixed","exceptions"})for(id n:{1u,7u,47u})for(id w:{1u,7u,33u})compare(fixture(kind,n,w));
    Input all;all.files=1;all.types={{1,0,3}};all.rules={{0,1,1,1},{0,2,2,1},{0,3,3,1}};all.objects={{10,1},{11,1}};all.explicit_links={{{2,1},{1,1},1},{{2,2},{1,2},1},{{2,3},{1,3},1},{{1,1},{2,1},1},{{1,3},{2,3},1}};compare(all);
    auto bad=fixture("mixed",7,4);bad.objects[0].who=bad.types[0].who;rejects([&]{Prepared p(bad);});bad=fixture("unique",7,4);bad.explicit_links.push_back(bad.explicit_links.front());rejects([&]{Prepared p(bad);});bad=fixture("repeated",7,4);bad.rules[0].source_root=99;rejects([&]{Prepared p(bad);});bad=fixture("repeated",7,4);bad.rules[1].target_path=bad.rules[0].target_path;rejects([&]{Prepared p(bad);});bad=fixture("repeated",7,4);bad.types[0].count=max_id;rejects([&]{Prepared p(bad);});
    std::cout<<"SEMANTIC_MODEL_CONTRACT_PASS 38 fixture cases + 5 negative cases\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
