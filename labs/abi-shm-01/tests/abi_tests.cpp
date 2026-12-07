#include "oracle.hpp"
#include <iostream>
using namespace v5abi;
unsigned positive=0,negative=0;
template<class F>void reject(F f){try{f();}catch(const std::exception&){++negative;return;}throw std::runtime_error("negative fixture accepted");}
int main(int argc,char** argv){try{
    if(argc>1&&std::string_view(argv[1])=="--child")return child_main(argc,argv);
    (void)native_probe<3>(1);(void)native_probe<66>(2);(void)native_probe<402>(2);positive+=3;
    struct Padded{std::uint8_t c;word a;std::uint16_t b;};auto padded=record(std::array{Shape{1,1},Shape{8,8},Shape{2,2}});Padded v{};require(padded.shape.size==sizeof(v)&&padded.shape.align==alignof(Padded)&&padded.offsets[0]==offsetof(Padded,c)&&padded.offsets[1]==offsetof(Padded,a)&&padded.offsets[2]==offsetof(Padded,b),"padding fixture");++positive;
    class Plain { public: std::uint16_t a; Payload b; Cell c[2]; };Plain plain{};auto cl=record(std::array{Shape{2,2},Shape{8,8},array({8,4},2)});require(cl.shape.size==sizeof(plain)&&cl.shape.align==alignof(Plain)&&cl.offsets[0]==offsetof(Plain,a)&&cl.offsets[1]==offsetof(Plain,b)&&cl.offsets[2]==offsetof(Plain,c),"class/union array ABI");++positive;
    reject([]{(void)record(std::array{Shape{1,3}});});reject([]{(void)array({8,8},0);});reject([]{(void)array({8,8},fixed_bit);});reject([]{(void)Layout(0,64);});
    for(id n:{1u,2u,7u,40u})for(auto kind:{"unique","repeated","mixed","exceptions"}){auto in=fixture(kind,n,1);Prepared p(in);Structural m(p,Structural::Mode::declarative);Layout l=native_probe<3>(n);auto expected=oracle<3>(in,l);
        for(bool shared:{false,true}){auto b=encode(compile(m,l,shared),l);auto view=open(b,l);auto name=unique_name();Mapping map;map.attach(name,l.total,true);auto mem=map.bytes();require(std::all_of(mem.begin(),mem.end(),[](std::byte a){return a==std::byte{};}),"fresh mapping not zero");execute(view,l,mem);require(std::equal(mem.begin(),mem.end(),expected.begin(),expected.end()),"native oracle mismatch");external_roundtrip(argv[0],name,l,mem);require(std::equal(mem.begin(),mem.end(),expected.begin(),expected.end()),"external restore mismatch");++positive;
            reject([&]{Mapping second;second.attach(unique_name(),l.total,true);});reject([&]{Mapping second;second.attach(name,l.total,true);});map.reset();reject([&]{Mapping second;second.attach(name,l.total,false);});map.attach(name,l.total,true);require(std::all_of(map.bytes().begin(),map.bytes().end(),[](std::byte a){return a==std::byte{};}),"LOAD reused old state");++positive;
            reject([&]{(void)open(b,l,generation+1);});reject([&]{(void)open(std::span<const word>(b).first(b.size()-1),l);});auto corrupt=b;corrupt.back()^=1;reject([&]{(void)open(corrupt,l);});corrupt=b;corrupt[10]=UINT64_MAX;corrupt.back()=hash_words(std::span<const word>(corrupt).first(corrupt.size()-1));reject([&]{(void)open(corrupt,l);});if(b[10]){corrupt=b;corrupt[header]=pack(l.total,l.refs);corrupt.back()=hash_words(std::span<const word>(corrupt).first(corrupt.size()-1));reject([&]{(void)open(corrupt,l);});}
        }
    }
    {Layout l(3,1);std::vector<std::byte> mem(l.total);id a=l.root(1)+l.chain,b=l.root(2)+l.chain,c=l.root(3)+l.chain,v=l.value(3,1),null=l.root(1)+l.nullable;resolve_aliases(l,mem,std::array{Alias{a,b,true,false},Alias{b,c,true,false},Alias{c,v,false,false}});require(get(mem,a)==l.address(v)&&get(mem,b)==l.address(v)&&get(mem,c)==l.address(v),"chain result");++positive;
    resolve_aliases(l,mem,std::array{Alias{null,l.root(2)+l.nullable,true,true}});require(get(mem,null)==0,"null pointer");++positive;auto before=mem;
    reject([&]{resolve_aliases(l,mem,std::array{Alias{a,b,true,false},Alias{b,a,true,false}});});reject([&]{resolve_aliases(l,mem,std::array{Alias{a,null,true,false}});});reject([&]{resolve_aliases(l,mem,std::array{Alias{a,v,false,false},Alias{a,v,false,false}});});reject([&]{resolve_aliases(l,mem,std::array{Alias{a,l.total,false,false}});});reject([&]{resolve_aliases(l,mem,std::array{Alias{a,null,true,true}});});put(mem,b,base+l.total);reject([&]{resolve_aliases(l,mem,std::array{Alias{a,b,true,false}});});put(mem,b,get(before,b));require(mem==before,"failed alias modified state");++positive;}
    std::cout<<"ABI_SHM_FIXTURES_PASS positive="<<positive<<" negative="<<negative<<"\n";return 0;
}catch(const std::exception& e){std::cerr<<"ABI_SHM_TEST_FAILED "<<e.what()<<'\n';return 1;}}
