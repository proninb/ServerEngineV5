// Same driver is compiled against unmodified frozen V4 in a separate target.
#include "project/semantic/identity.hpp"
#include <chrono>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iomanip>
#include <stdexcept>
#include <string>
#include <vector>
#include <limits>
#include <iterator>
namespace {
using namespace cw::server;
unsigned checks=0;
void check(bool ok,const char* label){++checks;if(!ok)throw std::runtime_error(label);}
void need(bool ok,const char* label){if(!ok)throw std::runtime_error(label);}
std::uint32_t hash(std::string_view s){std::uint32_t h=2166136261u;for(unsigned char c:s){h^=c;h*=16777619u;}return h?h:1;}
struct digest {std::uint64_t h=14695981039346656037ull;void word(std::uint64_t v){for(unsigned i=0;i<8;++i){h^=static_cast<unsigned char>(v);h*=1099511628211ull;v>>=8;}}void text(std::string_view s){word(s.size());for(unsigned char c:s){h^=c;h*=1099511628211ull;}}};
string_id intern(string_table& s,std::string_view value){string_id id;need(succeeded(s.intern(value,id))&&id,"intern failed");return id;}
identity_ref resolve(identity_space& s,identity_ref parent,string_id name,identity_kind k){identity_ref id;need(succeeded(s.resolve(parent,name,k,id))&&id,"resolve failed");return id;}
void projection(const string_table& s,const identity_space& i,digest& d){
    d.word(s.size());d.word(s.byte_size());for(std::size_t k=1;k<=s.size();++k){const auto slot=static_cast<std::uint32_t>(k);d.text(s.spelling(slot));d.word(s.persisted_encoding_hash(slot));}
    d.word(i.size());for(std::size_t k=1;k<=i.size();++k){auto id=i.at_slot(static_cast<std::uint32_t>(k));identity_record r;need(i.record(id,r),"record projection");d.word(id.value());d.word(r.parent.value());d.word(r.name.value());}
}
void contract(){
    string_table s;identity_space i(s);string_id invalid;
    check(s.size()==0&&s.byte_size()==0&&!s.contains({})&&s.get({}).empty(),"empty strings");
    check(s.intern("",invalid)==server_status::project_configuration_invalid&&!invalid,"reject empty");
    auto a=intern(s,"Alpha");auto b=intern(s,"alpha");check(a.value()==1&&b.value()==2&&a!=b,"case-sensitive insertion order");
    check(intern(s,"Alpha")==a&&s.size()==2&&s.byte_size()==10,"dedup");
    check(!s.find("missing")&&s.spelling(0).empty()&&s.spelling(999).empty(),"unknown spelling");
    auto nul=intern(s,std::string_view("a\0b",3));check(s.get(nul)==std::string_view("a\0b",3),"exact byte spelling");
    constexpr std::string_view c1="CUdqOoFXoC",c2="VysozIbObV";
    check(hash(c1)==hash(c2),"real FNV collision");string_id x,y;
    check(succeeded(s.intern_prehashed(c1,hash(c1),x))&&succeeded(s.intern_prehashed(c2,hash(c2),y))&&x!=y,"collision full comparison");
    check(s.find_prehashed(c1,hash(c1))==x&&s.find(c2)==y&&s.persisted_encoding_hash(x.value())==hash(c1),"prehashed lookup");
    auto long_id=intern(s,std::string(8192,'q')+"unique_suffix");auto suffix=s.get(long_id).substr(8192);auto suffix_id=intern(s,suffix);check(s.get(suffix_id)=="unique_suffix","self arena substring");
    check(i.root().value()==1&&i.size()==1&&i.contains(i.root()),"intrinsic root");
    identity_record rr;check(i.record(i.root(),rr)&&!rr.parent&&!rr.name,"root record");
    auto ns=resolve(i,i.root(),a,identity_kind::namespace_scope);auto type=resolve(i,i.root(),a,identity_kind::type);auto obj=resolve(i,i.root(),a,identity_kind::object);
    check(ns.value()==0x40000002u&&type.value()==0x80000003u&&obj.value()==0xc0000004u,"packed kind and slot");
    check(resolve(i,i.root(),a,identity_kind::type)==type&&i.size()==4,"reopen WHO");
    auto nested=resolve(i,ns,a,identity_kind::type);check(nested!=type&&i.find(ns,a,identity_kind::type)==nested,"parent distinguishes WHO");
    check(i.record(nested,rr)&&rr.parent==ns&&rr.name==a,"exact WHO record");
    check(!i.contains(identity_ref::from_raw(type.slot()|0xc0000000u))&&!i.contains(identity_ref::from_raw(0x80000001u)),"wrong packed kind");
    check(!identity_ref::from_raw(0xc0000000u)&&!i.at_slot(0)&&!i.at_slot(999),"invalid slot");
    identity_ref failed=type;check(i.resolve({},a,identity_kind::object,failed)==server_status::project_configuration_invalid&&!failed,"invalid parent");
    check(i.resolve(ns,{},identity_kind::object,failed)==server_status::project_configuration_invalid&&!failed,"invalid name");
    check(i.resolve(ns,a,identity_kind::root,failed)==server_status::project_configuration_invalid&&!failed,"reject another root");
    check(!i.find(ns,b,identity_kind::object)&&i.size()==5,"lookup no mutation");
    // identity layer preserves generic parent/kind tuple; legality belongs to parser.
    auto member=resolve(i,obj,b,identity_kind::object);check(i.contains(member),"identity tuple under object");
    std::vector<string_id> names;std::vector<identity_ref> ids;
    for(unsigned n=0;n<25000;++n){auto name=intern(s,"name_"+std::to_string(n));names.push_back(name);ids.push_back(resolve(i,ns,name,identity_kind::object));}
    for(unsigned n=0;n<names.size();++n){auto name="name_"+std::to_string(n);check(s.find(name)==names[n]&&s.get(names[n])==name,"growth keeps string IDs");check(i.find(ns,names[n],identity_kind::object)==ids[n]&&i.at_slot(ids[n].slot())==ids[n],"growth keeps WHO");}
    check(s.get(x)==c1&&s.get(y)==c2&&s.get(suffix_id)=="unique_suffix","collision survives growth");
    digest d;projection(s,i,d);std::cout<<"IDENTITY_CONTRACT_PASS "<<checks<<" checks\n"<<"PROJECTION "<<s.size()<<' '<<i.size()<<' '<<s.byte_size()<<' '<<std::hex<<d.h<<std::dec<<'\n';
    // Exact table rows as well as digest: no collision-based acceptance.
    constexpr char hex[]="0123456789abcdef";
    for(std::size_t k=1;k<=s.size();++k){auto slot=static_cast<std::uint32_t>(k);std::cout<<"STRING "<<slot<<' '<<s.persisted_encoding_hash(slot)<<' ';for(unsigned char c:s.spelling(slot))std::cout<<hex[c>>4]<<hex[c&15];std::cout<<'\n';}
    for(std::size_t k=1;k<=i.size();++k){auto id=i.at_slot(static_cast<std::uint32_t>(k));identity_record r;need(i.record(id,r),"exact WHO record");std::cout<<"WHO "<<id.value()<<' '<<r.parent.value()<<' '<<r.name.value()<<'\n';}

}
using clock_type=std::chrono::steady_clock;
double elapsed(clock_type::time_point t){return std::chrono::duration<double,std::milli>(clock_type::now()-t).count();}
void bench(){
    constexpr unsigned unique=300000, lookups=2000000;
    std::vector<std::string> names;names.reserve(unique);for(unsigned n=0;n<unique;++n)names.push_back("PLC_element_"+std::to_string(n));
    string_table s;identity_space i(s);std::vector<string_id> ids(unique);std::vector<identity_ref> who(unique);std::vector<identity_ref> parents;
    for(unsigned n=0;n<256;++n)parents.push_back(resolve(i,i.root(),intern(s,"Section_"+std::to_string(n)),identity_kind::namespace_scope));
    auto t=clock_type::now();for(unsigned n=0;n<unique;++n)ids[n]=intern(s,names[n]);const auto string_ms=elapsed(t);
    t=clock_type::now();for(unsigned n=0;n<unique;++n)who[n]=resolve(i,parents[n%256],ids[n],identity_kind::object);const auto identity_ms=elapsed(t);
    std::uint64_t sum=0;std::uint32_t random=20261207; t=clock_type::now();
    for(unsigned n=0;n<lookups;++n){random=random*1664525u+1013904223u;auto k=random%unique;auto id=intern(s,names[k]);auto w=resolve(i,parents[k%256],id,identity_kind::object);need(id==ids[k]&&w==who[k],"bench lookup changed");sum+=w.value();}
    const auto repeated_ms=elapsed(t);digest d;projection(s,i,d);std::cout<<"BENCH_PASS "<<unique<<' '<<lookups<<' '<<sum<<' '<<std::hex<<d.h<<std::dec<<'\n';
    std::cerr<<std::setprecision(10)<<"{\"string_insert_ms\":"<<string_ms<<",\"who_insert_ms\":"<<identity_ms<<",\"repeated_ms\":"<<repeated_ms<<"}\n";
}
void replay(const char* file){
    std::ifstream in(file,std::ios::binary);need(static_cast<bool>(in),"open real trace");std::string bytes((std::istreambuf_iterator<char>(in)),std::istreambuf_iterator<char>{});need(!in.bad(),"read real trace");
    std::vector<std::string_view> words;std::size_t offset=0;
    while(offset<bytes.size()){need(bytes.size()-offset>=4,"trace length");std::uint32_t n=0;for(unsigned k=0;k<4;++k)n|=static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[offset+k]))<<(8*k);offset+=4;need(n&&n<=bytes.size()-offset,"trace range");words.emplace_back(bytes.data()+offset,n);offset+=n;}
    need(!words.empty(),"empty trace");string_table s;identity_space i(s);std::vector<string_id> ids(words.size());auto t=clock_type::now();for(std::size_t k=0;k<words.size();++k)ids[k]=intern(s,words[k]);const auto ms=elapsed(t);
    digest d;for(auto id:ids)d.word(id.value());projection(s,i,d);std::cout<<"REPLAY_PASS "<<words.size()<<' '<<s.size()<<' '<<s.byte_size()<<' '<<std::hex<<d.h<<std::dec<<'\n';std::cerr<<std::setprecision(10)<<"{\"intern_ms\":"<<ms<<"}\n";
}
}
int main(int argc,char** argv){try{if(argc==1)contract();else if(argc==2&&std::string_view(argv[1])=="--bench")bench();else if(argc==3&&std::string_view(argv[1])=="--replay")replay(argv[2]);else throw std::runtime_error("invalid arguments");return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
