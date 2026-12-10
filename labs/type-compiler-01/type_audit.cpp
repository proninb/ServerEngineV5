#include "type_compiler.hpp"
#include "frontend_preparation.hpp"
#include <iomanip>
#include <iostream>
#include <cstddef>
using namespace v5;
using namespace v5::types;
namespace {
void require(bool ok,const char* msg){if(!ok)throw Error(msg);}
void add_blob(source::Store& s,std::string name,std::string data){source::Blob b;b.raw=std::move(data);source::lex(b);auto id=source::narrow(s.blobs.size());s.blobs.push_back(std::move(b));s.files.push_back({std::move(name),id});}
constexpr auto prelude_name="__v5_project_predefines__.h";
pp::Result process(const pp::FileCatalogIndex& c,const std::string& name,bool prelude=false){return pp::Processor(c,true,{},pp::ContextPolicy::serverengine).run(prelude?std::vector<std::string>{prelude_name,name}:std::vector<std::string>{name});}
Compiler compile(const std::string& code,IdentityPolicy policy=IdentityPolicy::cpp){source::Store s;add_blob(s,"fixture.h",code);pp::FileCatalogIndex cat(s);Compiler c(policy);c.consume(process(cat,"fixture.h"));return c;}
namespace native {
struct A{int x;double y;}; struct B{int x;double y;};
struct E{}; struct EChild:E{int value;};
struct D:A{double z;}; struct F{double d;}; struct M:A,F{double tail;};
union U{int x;double y;}; struct R{int& r;int* p;char arr[3][5];};
template<class T,int N>struct Array{T values[N]{};};
template<class T,int L,int H>struct Bounded:Array<T,H-L+1>{};
struct Use{Bounded<double,1,3> x;Array<int,4> y;};
template<class T>struct Specialized{T& in;T out;};
template<>struct Specialized<bool>{bool invert;bool& in;bool out;};
template<class T,int N>struct Mix{T values[N];};
template<>struct Mix<int,3>{double value;};
}
void self_test(){unsigned pos=0,neg=0;auto test=[&](bool b,const char* m){require(b,m);++pos;};
    auto c=compile(R"(
using I = int; typedef double Real; using String=char[256];
struct A { I x; Real y; }; struct B { I x; Real y; };
struct Multi {int *p, v, a[3], &r;}; using P=int*; struct Qual {const P p; const int* q;};
struct E {}; struct EChild : E { int value; };
struct D : A { double z; }; struct F{double d;}; struct M : A, F {double tail;};
union U {int x;double y;}; struct R {int& r;int* p;char arr[3][5];};
template<typename T,int N> struct [[cw::index(values)]] Array{T values[N]{};};
template<class T,int L,int H> struct Bounded : Array<T,H-L+1> {};
struct Use { Bounded<double,1,3> x; Array<int,4> y; };
template<typename T> struct Box{T value;}; struct Nested{Box<Box<int>> x;};
using RefAlias=int&; struct RefUse{RefAlias value;};
struct Forward; struct Holds {Forward* p;}; struct Forward{int value;};
class C {private: int x=4; public: int call(void) const noexcept{return x;} };
static bool active=true;
)");
#define ABI(T) test(c.get(#T).size==sizeof(native::T),#T " size");test(c.get(#T).alignment==alignof(native::T),#T " alignment")
    test(sizeof(void*)==8,"64-bit ABI required");
#ifdef _WIN32
    test(c.get("long").size==sizeof(long),"LLP64 long size");test(c.get("long").alignment==alignof(long),"LLP64 long alignment");
#endif
    ABI(A);ABI(B);ABI(E);ABI(EChild);ABI(D);ABI(F);ABI(M);ABI(U);ABI(R);ABI(Use);
#undef ABI
    test(c.get("A").members[1].offset==offsetof(native::A,y),"A.y offset");test(c.get("Use").members[1].offset==offsetof(native::Use,y),"Use.y offset");
    native::D d{};native::M m{};native::EChild e{};auto offset=[](const auto& a,const auto& b){return reinterpret_cast<const char*>(&b)-reinterpret_cast<const char*>(&a);};
    test(c.get("D").members[0].offset==static_cast<Size>(offset(d,d.z)),"derived member offset");test(c.get("M").bases[1].offset==static_cast<Size>(offset(m,static_cast<native::F&>(m))),"second base offset");test(c.get("EChild").members[0].offset==static_cast<Size>(offset(e,e.value)),"empty base offset");
    test(c.get("Multi").size==32,"multiple member declarators");test(c.get("Multi").members[0].size==8&&c.get("Multi").members[1].size==4&&c.get("Multi").members[2].size==12&&c.get("Multi").members[3].reference,"independent declarators");test(c.get("Qual").members[0].type!=c.get("Qual").members[1].type,"const pointer versus pointer to const");test(c.get("R").members[0].reference,"reference slot");test(c.get("RefUse").members[0].reference,"reference alias slot");test(c.types()[c.get("R").members[2].type].extent==3,"outer array extent");test(c.get("R").members[2].size==15,"multidimensional array size");test(c.get("Nested").size==4,"nested template closing brackets");test(c.get("String").size==256,"array alias");test(c.get("U").members[1].offset==0,"union overlap");test(c.get("Forward").size==4,"forward definition");test(c.get("Holds").size==8,"incomplete pointer");test(c.get("A").shape==c.get("B").shape,"shared physical shape");test(c.identity("A")!=c.identity("B"),"nominal identity");test(c.get("Array<int,4>").size==16,"integer template bound");test(c.get("Bounded<double,1,3>").size==24,"dependent base");test(c.globals().size()==1&&c.globals()[0].static_storage,"global deferred");test(c.records().back().callables.size()==1,"opaque callable");test(c.records().back().members[0].init==Text{"4"},"member default");
    source::Store store;add_blob(store,"shared.h","#pragma once\nstruct Shared{int a;};\n");add_blob(store,"one.h","#include \"shared.h\"\nstruct One:Shared{int b;};\n");add_blob(store,"two.h","#include \"shared.h\"\nstruct Two:Shared{int b;};\n");pp::FileCatalogIndex idx(store);Compiler shared;shared.consume(process(idx,"one.h"));shared.consume(process(idx,"two.h"));test(shared.records().size()==4,"repeat include nominal identity");test(shared.identity("One")!=shared.identity("Two"),"separate nominal identity");
    auto spec=compile(R"(
using Boolean=bool; using I=int;
template<class T>struct Specialized{T& in;T out;};
template<>struct Specialized<Boolean>{bool invert=false;Boolean& in=unconnected;Boolean out;};
template<class T,int N>struct Mix{T values[N];};
template<>struct Mix<I,1+2>{double value;};
struct Probe{Specialized<bool> a; Specialized<Boolean> b; Specialized<int> c; Mix<int,3> d; Mix<int,4> e;};
)");
    const auto& probe=spec.get("Probe");auto sid=spec.identity("Specialized<bool>");
    test(probe.members[0].type==sid&&probe.members[1].type==sid,"alias specialization identity");
    test(probe.members[2].type!=sid,"primary specialization identity");
    test(spec.get("Specialized<bool>").size==sizeof(native::Specialized<bool>),"specialized size");
    test(spec.get("Specialized<bool>").alignment==alignof(native::Specialized<bool>),"specialized alignment");
    bool value=false;native::Specialized<bool> sample{false,value,false};
    test(spec.get("Specialized<bool>").members[2].offset==static_cast<Size>(offset(sample,sample.out)),"specialized member offset");
    test(spec.get("Specialized<int>").size==sizeof(native::Specialized<int>),"primary size");
    test(spec.get("Mix<int,3>").size==sizeof(native::Mix<int,3>),"evaluated integer specialization");
    test(spec.get("Mix<int,4>").size==sizeof(native::Mix<int,4>),"integer primary");
    test(spec.types()[sid].type_arguments==std::vector<Id>{spec.identity("bool")},"specialization retains arguments");
    test(spec.records()[spec.types()[sid].definition].primary_template!=0,"specialization retains primary definition");
    test(spec.records()[spec.types()[probe.members[2].type].definition].primary_template==0,"primary not specialization");
    test(spec.records()[spec.types()[sid].definition].members[0].init==Text{"false"},"specialized initializer");
    source::Store ss;add_blob(ss,"s.h","#pragma once\ntemplate<class T>struct S{T x;};template<>struct S<bool>{int y;};\n");add_blob(ss,"a.h","#include \"s.h\"\nstruct A{S<bool> a;};");add_blob(ss,"b.h","#include \"s.h\"\nstruct B{S<bool> b;};");pp::FileCatalogIndex si(ss);Compiler sc;sc.consume(process(si,"a.h"));sc.consume(process(si,"b.h"));test(sc.get("A").members[0].type==sc.get("B").members[0].type,"repeated specialization include");
    for(auto code:{"template<>struct Missing<bool>{int x;};","template<class T>struct S{T x;};template<>struct S<bool,int>{int x;};","template<class T>struct S{T x;};template<class T>struct S<T*>{int x;};","template<class T>struct S{T x;};struct A{S<bool> x;};template<>struct S<bool>{int x;};","using B=bool;template<class T>struct S{T x;};template<>struct S<B>{int x;};template<>struct S<bool>{float x;};","template<class T>struct S{T x;};template<>struct S<bool>;","template<>struct S{int x;};","template<>using B=int;"}){bool failed=false;try{(void)compile(code);}catch(const Error&){failed=true;}require(failed,code);++neg;}
    for(auto code:{"struct A{Unknown x;};","struct A{A x;};","struct A; struct B{A a;}; struct A{int x;};","struct A{int x[0];};","struct A{int x[-1];};","struct A{int x[2147483647];};","struct A{void x;};","struct A{void& x;};","union A{int& x;};","struct A{int x; int x;};","struct A{virtual int f();};","struct A{int x:3;};","struct A{int x, f();};","struct A{int x;}; struct B:virtual A{};","struct A{}; struct B:A,A{};","struct A{}; struct B:A{A a;};","template<int N> struct A{int x[N];}; struct B{A<1/0> a;};","template<int N> struct A{int x[N];}; struct B{A<2147483647+1> a;};","template<typename T> struct A{T x;}; struct B{A<1> a;};","struct A{int x;}; struct A{int x;};","struct A{int x","using A=Missing;","struct A{alignas(16) int x;};","struct A{static int x;};","struct A{A():x(1){} int x;};","using R=int&; struct A{R* value;};","struct A{const void& value;};","struct A{[[no_unique_address]] int x;};"}){bool failed=false;try{(void)compile(code);}catch(const Error&){failed=true;}require(failed,code);++neg;}
    std::cout<<"TYPE_COMPILER_CONTRACT_PASS positive="<<pos<<" negative="<<neg<<"\n";
}
// Source-derived V4 contracts, checked as semantic properties, not merely syntax.
void v4_scope_test(){unsigned n=0;auto check=[&](bool ok,const char* label){require(ok,label);++n;};
    auto c=compile(R"(
namespace N { struct A{int x;}; struct Leaf; }
namespace Q { struct A{double x;}; }
namespace N { struct Node{Leaf* next; A data;}; struct Leaf{int x;}; }
namespace N { template<class T,int N> struct Box{T data[N];}; }
using S=short;
struct C{N::Box<S,4> data; Q::A q; ::N::A n;};
namespace P { struct A{char x;}; template<class T> struct Wrap{A data;T x;}; }
namespace Q { struct Use{P::Wrap<A> obj;}; }
)",IdentityPolicy::v4);
    check(c.identity("N::A")!=c.identity("Q::A"),"namespace WHO separation");
    check(c.get("N::Node").members[1].type==c.identity("N::A"),"lexical lookup in reopened namespace");
    check(c.get("N::Leaf").size==4,"forward definition in namespace");
    check(c.get("C").members[0].type==c.identity("N::Box<S,4>"),"qualified template lookup");
    check(c.get("N::Box<S,4>").size==8,"qualified template layout");
    check(c.get("C").members[1].type==c.identity("Q::A"),"qualified record lookup");
    check(c.get("C").members[2].type==c.identity("N::A"),"absolute record lookup");
    auto& wrap=c.get("P::Wrap<Q::A>");
    check(wrap.members[0].type==c.identity("P::A"),"definition lexical scope, not caller scope");
    check(wrap.members[1].type==c.identity("Q::A"),"template argument caller scope");
    check(c.get("::N::A").size==4,"absolute query");
    auto a=compile(R"(
using PLC_INT = short;
using PLC_WORD = unsigned short;
template<typename T,int N,int Lower> struct IecArray { T values[N]; };
struct Device { IecArray<short,6,1> Flags; IecArray<PLC_INT,6,1> Backup;
IecArray<PLC_INT,6,1> BackupAgain; IecArray<short,6,0> Other; };
using Alias=PLC_INT;
using U_BOOL=bool;
template<class T> struct S{T value;}; template<> struct S<U_BOOL>{int inversion;};
struct Use{S<U_BOOL> a;S<bool> b;};
)",IdentityPolicy::v4);
    auto& d=a.get("Device");check(d.members[0].type!=d.members[1].type&&d.members[0].type!=d.members[3].type&&d.members[1].type==d.members[2].type,"V4 requested template nominal alias identity");
    check(a.get("IecArray<short,6,1>").shape==a.get("IecArray<PLC_INT,6,1>").shape,"same physical shape, separate WHO");
    check(a.identity("PLC_INT")!=a.identity("short")&&a.identity("Alias")!=a.identity("PLC_INT"),"nominal scalar alias chain");
    check(a.get("S<U_BOOL>").size==4&&a.get("S<bool>").size==1,"V4 alias-specific specialization");
    check(a.get("Use").members[0].type!=a.get("Use").members[1].type,"V4 bool/alias specialization identity");
    auto self=compile("namespace N{template<class T>struct Box{Box* a;Box<T>* b;T value;};struct Probe{Box<int> x;};}",IdentityPolicy::v4);
    auto& b=self.get("N::Box<int>");check(b.members[0].type==b.members[1].type,"injected template self name");
    auto repeat_alias=compile("namespace N{using I=short;};namespace N{using I=short;};",IdentityPolicy::v4);check(repeat_alias.alias_table().size()==1,"V4 repeated alias");
    source::Store store;add_blob(store,"a.h","namespace N{struct Leaf;}");add_blob(store,"b.h","namespace N{struct Node{Leaf* next;};struct Leaf{int x;};}");pp::FileCatalogIndex index(store);Compiler roots(IdentityPolicy::v4);roots.consume(process(index,"a.h"));roots.consume(process(index,"b.h"));check(roots.get("N::Leaf").size==4&&roots.get("N::Node").size==8,"V4 multi-root namespace forward case");
    auto capture=compile("namespace N{struct A{int x;int& r;A():r(x){} int& operator[](int i){return x;}};}",IdentityPolicy::v4);check(capture.records().back().callables.size()==2,"constructor and subscript declaration retained, not executed");
    for(auto code:{"namespace N{struct A{};}struct B{A a;};","namespace N{struct A{};}namespace Q{namespace N{};struct B{N::A a;};}","namespace N{} struct N{};","struct N{};namespace N{}","namespace N{struct A{};","namespace N{using I=short;using I=int;}","using I=short;typedef short I;","template<class T>struct A{int T;};"}){bool failed=false;try{(void)compile(code,IdentityPolicy::v4);}catch(const Error&){failed=true;}check(failed,code);}
    std::cout<<"V4_SCOPE_CONTRACT_PASS checks="<<n<<" construction_semantics=DEFERRED\n";
}
std::string quote(std::string_view s){std::string out="\"";for(unsigned char c:s){if(c=='"'||c=='\\'){out+='\\';out+=static_cast<char>(c);}else if(c<32){constexpr auto hex="0123456789abcdef";out+="\\u00";out+=hex[c>>4];out+=hex[c&15];}else out+=static_cast<char>(c);}return out+'"';}
void dump(const Compiler& c,const source::fs::path& path){
    std::ofstream out(path,std::ios::binary);if(!out)throw Error("cannot write type catalog");
    auto text=[&](const Text& t){out<<'[';bool comma=false;for(auto& token:t){if(comma)out<<',';comma=true;out<<quote(token);}out<<']';};
    auto expr=[&](const TypeExpr& t){out<<"{\"name\":"<<quote(t.name)<<",\"pointers\":"<<t.pointers<<",\"reference\":"<<(t.ref?"true":"false")<<",\"const\":"<<(t.cnst?"true":"false")<<",\"arguments\":[";bool sep=false;for(auto& a:t.args){if(sep)out<<',';sep=true;text(a);}out<<"],\"dimensions\":[";sep=false;for(auto& a:t.dims){if(sep)out<<',';sep=true;text(a);}out<<"]}";};
    out<<"{\"scope\":\"LLP64 bounded data ABI; nominal IDs local to compilation\",\"identity_policy\":\"v4\",\"namespaces\":[";bool nssep=false;for(auto& ns:c.scope_names()){if(nssep)out<<',';nssep=true;out<<quote(ns);}out<<"],\"types\":[";bool comma=false;Id id=0;
    for(auto& n:c.types()){if(!id){++id;continue;}if(comma)out<<',';comma=true;out<<"\n{\"id\":"<<id++<<",\"name\":"<<quote(n.name)<<",\"definition\":"<<n.definition<<",\"category\":"<<quote(n.category)<<",\"element\":"<<n.element<<",\"extent\":"<<n.extent<<",\"complete\":"<<(n.complete?"true":"false")<<",\"size\":"<<n.layout.size<<",\"alignment\":"<<n.layout.alignment<<",\"shape\":"<<n.layout.shape<<",\"type_arguments\":[";bool argsep=false;for(auto x:n.type_arguments){if(argsep)out<<',';argsep=true;out<<x;}out<<"],\"integer_arguments\":[";argsep=false;for(auto x:n.int_arguments){if(argsep)out<<',';argsep=true;out<<x;}out<<']';
        auto slots=[&](const char* key,const auto& list){out<<",\""<<key<<"\":[";bool sep=false;for(auto& s:list){if(sep)out<<',';sep=true;out<<"{\"name\":"<<quote(s.name)<<",\"type\":"<<s.type<<",\"offset\":"<<s.offset<<",\"size\":"<<s.size<<",\"alignment\":"<<s.alignment<<",\"reference\":"<<(s.reference?"true":"false")<<'}';}out<<']';};slots("bases",n.layout.bases);slots("members",n.layout.members);out<<'}';}
    out<<"\n],\"definitions\":[";comma=false;id=0;
    for(auto& d:c.records()){if(!id){++id;continue;}if(comma)out<<',';comma=true;out<<"\n{\"id\":"<<id++<<",\"name\":"<<quote(d.name)<<",\"kind\":"<<quote(d.kind)<<",\"location\":"<<quote(d.location)<<",\"primary_template\":"<<d.primary_template<<",\"complete\":"<<(d.complete?"true":"false")<<",\"attributes\":";text(d.attributes);out<<",\"parameters\":[";bool sep=false;for(auto& p:d.params){if(sep)out<<',';sep=true;out<<"{\"name\":"<<quote(p.name)<<",\"integer\":"<<(p.integer?"true":"false")<<'}';}out<<"],\"bases\":[";sep=false;for(auto& b:d.bases){if(sep)out<<',';sep=true;expr(b);}out<<"],\"members\":[";sep=false;for(auto& m:d.members){if(sep)out<<',';sep=true;out<<"{\"name\":"<<quote(m.name)<<",\"location\":"<<quote(m.location)<<",\"type\":";expr(m.type);out<<",\"initializer\":";text(m.init);out<<",\"attributes\":";text(m.attributes);out<<'}';}out<<"],\"callables\":[";sep=false;for(auto& a:d.callables){if(sep)out<<',';sep=true;text(a);}out<<"]}";}
    out<<"\n],\"aliases\":[";comma=false;for(auto& [name,i]:c.alias_table()){if(comma)out<<',';comma=true;out<<"{\"name\":"<<quote(name)<<",\"target\":"<<c.alias_target(i)<<'}';}
    out<<"],\"deferred_objects\":[";comma=false;for(auto& o:c.globals()){if(comma)out<<',';comma=true;out<<"{\"name\":"<<quote(o.name)<<",\"location\":"<<quote(o.location)<<",\"type\":";expr(o.type);out<<",\"resolved\":"<<o.resolved<<",\"static_storage\":"<<(o.static_storage?"true":"false")<<",\"initializer\":";text(o.init);out<<'}';}out<<"]}\n";if(!out)throw Error("type catalog write failed");
}
}
int main(int argc,char** argv){try{if(argc==2&&std::string_view(argv[1])=="--self-test"){self_test();return 0;}if(argc==2&&std::string_view(argv[1])=="--v4-scope-test"){v4_scope_test();return 0;}
    if(argc>=3&&std::string_view(argv[1])=="--v4-fixture"){source::Store store;std::vector<std::string> roots;for(int i=2;i<argc;++i){auto name="fixture-"+std::to_string(i-2)+".h";add_blob(store,name,source::read_file(argv[i]));roots.push_back(name);}pp::FileCatalogIndex cat(store);Compiler c(IdentityPolicy::v4);try{for(auto& name:roots)c.consume(process(cat,name));std::cout<<"ACCEPT\n";return 0;}catch(const Error& e){std::cout<<"REJECT\t"<<e.what()<<'\n';return 0;}catch(const pp::Error& e){std::cout<<"REJECT\t"<<e.what()<<'\n';return 0;}}if(argc!=8)throw Error("usage: type_audit rounds workers root catalog entries predefines output-directory");auto rounds=std::stoi(argv[1]);auto workers=static_cast<unsigned>(std::stoul(argv[2]));require(rounds>=1&&rounds<=30&&workers>=1&&workers<=64,"invalid rounds/workers");auto input=source::manifest(argv[4]);auto entries=source::manifest(argv[5]);auto prelude=source::read_file(argv[6]);auto out=source::fs::path(argv[7]);std::uint64_t expected=0,expected_pp=0;bool found=false;
    for(int round=0;round<=rounds;++round){auto t=source::Clock::now();auto s=source::acquire_read_lex(argv[3],input,workers);if(!prelude.empty())add_blob(s,prelude_name,prelude);auto acquire=source::elapsed(t);t=source::Clock::now();pp::FileCatalogIndex cat(s);auto setup=source::elapsed(t);Compiler compiler(IdentityPolicy::v4);double pp_ms=0,type_ms=0,digest_ms=0;std::uint64_t tokens=0;unsigned roots=0;source::Digest pd;
        for(auto& e:entries){if(e.role!='H')continue;try{t=source::Clock::now();auto r=process(cat,e.path,!prelude.empty());pp_ms+=source::elapsed(t);tokens+=r.output.count;t=source::Clock::now();compiler.consume(r);type_ms+=source::elapsed(t);t=source::Clock::now();pd.byte(static_cast<unsigned char>(e.role));pd.text(e.path);pd.word(r.digest());digest_ms+=source::elapsed(t);++roots;std::cerr<<"TYPE_ROOT_PASS "<<roots<<" "<<e.path<<" definitions="<<compiler.records().size()-1<<'\n';}catch(const std::exception& ex){std::cerr<<"TYPE_ROOT_FAILED "<<roots+1<<" "<<e.path<<": "<<ex.what()<<'\n';throw;}}
        require(roots>0,"no Header roots");t=source::Clock::now();auto d=compiler.digest();digest_ms+=source::elapsed(t);if(found&&(d!=expected||pd.value!=expected_pp))throw Error("non-deterministic type or preprocessing digest");expected=d;expected_pp=pd.value;found=true;if(round==rounds)dump(compiler,out/"type-catalog.json");std::size_t templates=0,members=0,bases=0,callables=0,incomplete=0;for(auto& x:compiler.records()){templates+=!x.params.empty();members+=x.members.size();bases+=x.bases.size();callables+=x.callables.size();}for(std::size_t i=1;i<compiler.types().size();++i)incomplete+=!compiler.types()[i].complete;
        std::cout<<std::setprecision(12)<<"{\"round\":"<<round<<",\"headers\":"<<roots<<",\"catalog_files\":"<<s.files.size()<<",\"tokens\":"<<tokens<<",\"definitions\":"<<compiler.records().size()-1<<",\"nominal_types\":"<<compiler.types().size()-1<<",\"incomplete\":"<<incomplete<<",\"templates\":"<<templates<<",\"members\":"<<members<<",\"bases\":"<<bases<<",\"callables\":"<<callables<<",\"aliases\":"<<compiler.alias_table().size()<<",\"deferred_objects\":"<<compiler.globals().size()<<",\"shapes\":"<<compiler.shape_count()<<",\"acquire_ms\":"<<acquire<<",\"setup_ms\":"<<setup<<",\"pp_ms\":"<<pp_ms<<",\"type_ms\":"<<type_ms<<",\"verify_ms\":"<<digest_ms<<",\"digest\":\""<<std::hex<<d<<"\",\"pp_digest\":\""<<pd.value<<std::dec<<"\"}\n"<<std::flush;
    }return 0;
}catch(const std::exception& e){std::cerr<<"TYPE_COMPILER_FAILED "<<e.what()<<'\n';return 1;}}
