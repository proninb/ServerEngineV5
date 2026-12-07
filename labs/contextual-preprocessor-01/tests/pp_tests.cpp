#include "contextual_pp.hpp"
#include <iostream>
using namespace v5::pp;
static unsigned positive=0,negative=0;
Store store(std::initializer_list<std::pair<std::string,std::string>> files){Store s;for(auto& [name,text]:files){Blob b;b.raw=text;lex(b);s.files.push_back({name,narrow(s.blobs.size())});s.blobs.push_back(std::move(b));}return s;}
std::string joined(const Result& r){std::string s;r.output.visit([&](Ref ref){if(!s.empty())s+=' ';s+=r.text(ref);});return s;}
void check(bool ok,const std::string& why){if(!ok)throw std::runtime_error(why);}
void test(std::string src,std::string expect){auto s=store({{"main.cpp",src}});auto a=Processor(s,false).run({"main.cpp"});auto b=Processor(s,true).run({"main.cpp"});check(joined(a)==expect,"Expected ["+expect+"] got ["+joined(a)+"]");check(a.digest()==b.digest()&&joined(a)==joined(b),"storage equivalence");++positive;}
void reject(std::string src,Limits l={}){auto s=store({{"main.cpp",src}});try{auto r=Processor(s,true,l).run({"main.cpp"});(void)r;}catch(const v5::pp::Error&){++negative;return;}throw std::runtime_error("expected rejection: "+src);}
int main(){try{
 test("int x;\nint y;","int x ; int y ;");
 test("#define A 7\nA A\n#undef A\nA","7 7 A");
 test("#define A B\n#define B 9\nA\n#undef B\n#define B 10\nA","9 10");
 test("#define A A\nA","A");test("#define A B\n#define B A\nA B","A B");
 test("#define F(x) x+x\nF(2) F(F(1))","2 + 2 1 + 1 + 1 + 1");
 test("#define F(x) x\n#define ALIAS F\nALIAS(7)","7");
 test("#define F(x) x\nF\n(1)","1");
 test("#define F(x,y) x y\nF((a,b),c)","( a , b ) c");
 test("#define F() 8\nF() F","8 F");test("#define F(x) x\nF() a","a");
 test("#define F (7)\nF","( 7 )");
 test("#define CAT(a,b) a##b\n#define xy 5\nCAT(x,y)","5");
 test("#define P(a,b,c) a##b##c\nP(x,y,z)","xyz");
 test("#define S(x) #x\nS(a   + b) S(a\n b) S(\"a\\b\") S()","\"a + b\" \"a b\" \"\\\"a\\\\b\\\"\" \"\"");
 test("#define S(x) #x\n#define X(x) S(a x)\nX(b)","\"a b\"");
 test("#define A 4\n#define S(x) #x\n#define X(x) S(x)\nS(A) X(A)","\"A\" \"4\"");
 test("#define V(a,...) a __VA_ARGS__\nV(x,y,z) V(x)","x y , z x");
 test("#define V(...) __VA_ARGS__\nV(a,b,c) V()","a , b , c");
 test("#if 0\n#error dead\n#if 1/0\n#error dead\n#endif\n#elif 1\nyes\n#else\nno\n#endif","yes");
 test("#define X 3\n#if defined X && !defined(Y) && X*2==6\nyes\n#endif","yes");
 test("#if 1 || (1/0)\nyes\n#endif\n#if 0 && (1/0)\nno\n#endif","yes");
 test("#if 0x10 == 020 && 0b10==2 && 1'000 == 1000 && -4+9==5\nyes\n#endif","yes");
 test("#if true && !false && !MISSING\nyes\n#endif","yes");
 test("#define X 1\n#define X 1\n#ifdef X\nX\n#endif","1");
 test("#define F(x) x \\\n+ 1\nF(2)","2 + 1");
 test("#define __cplusplus 202002\n#if __cplusplus >= 202002\nyes\n#endif","yes");
 test("#define X 3\n/*comment*/ X\n%:undef X\nX","3 X");
 test("#define F(x) x x\n#define A F\nA(A(1))","1 1 1 1");
 {auto s=store({{"main.cpp","#define T int\n#include \"inc.h\"\n#undef T\n#define T double\n#include \"inc.h\"\n#include \"guard.h\"\n#include \"guard.h\"\n#include <once.h>\n#include <once.h>\n"},{"inc.h","T value;"},{"guard.h","#ifndef G\n#define G\nint guard;\n#endif"},{"once.h","#pragma once\nint once;"}});auto a=Processor(s,false).run({"main.cpp"});auto b=Processor(s,true).run({"main.cpp"});check(joined(a)=="int value ; double value ; int guard ; int once ;","context/include");check(a.digest()==b.digest()&&a.occurrences.size()==6,"include provenance");++positive;}
 {auto s=store({{"main.cpp","#define H \"inc.h\"\n#include H\n"},{"inc.h","ok"},{"a/main.cpp","#include \"inc.h\""},{"a/inc.h","local"}});auto a=Processor(s,true).run({"main.cpp","a/main.cpp"});check(joined(a)=="ok local"&&a.occurrences.size()==4,"include lookup");++positive;}
 {auto s=store({{"a.h","#define X 1\n"},{"b.cpp","X\n"}});auto a=Processor(s,true).run({"a.h","b.cpp"});auto b=Processor(s,true).run({"b.cpp","a.h"});check(joined(a)=="1"&&joined(b)=="X","ordered roots");++positive;}
 {auto s=store({{"main.cpp","#define CAT(a,b) a##b\n#define S(x) #x\nCAT(a,b) S(foo + bar)"}});auto a=Processor(s,true).run({"main.cpp"});check(a.synthetic.size()==2&&a.synthetic[0].operands.size()==2&&a.synthetic[1].operands.size()==3,"generated operands provenance");++positive;}
 for(auto s:{"#include \"missing.h\"","#if 1\nx","#else","#endif","#if 0\n#else\n#else\n#endif","#define X 1\n#define X 2","#define F(a,a) a","#define F(a,) a","#define F(a) a\nF(1,2)","#define F(a) a\nF(","#define F(a) ##a","#define F(a) a##","#define F(a,b) a##b\nF(+,*)","#define F(a,b) a##b\nF(,b)","#define F(a) #z","#define F(...) __VA_OPT__(x)","__LINE__","__cplusplus","#ifdef __cplusplus\n#endif","#if __has_include(\"x\")\n#endif","#if 1/0\n#endif","#if 9223372036854775807+1\n#endif","#if 1u\n#endif","#if 1<<2\n#endif","#if (1\n#endif","#if defined()\n#endif","#pragma pack(1)","#error stop","#include \"../outside.h\"","#define X __VA_ARGS__","#undef","#if 1\n#endif extra"})reject(s);
 reject("a b c d",Limits{100,2,10,10});reject("a b c d",Limits{2,100,10,10});
 {auto s=store({{"a.h","#include \"a.h\""}});try{auto a=Processor(s,true,Limits{1000,1000,3,10}).run({"a.h"});(void)a;throw std::runtime_error("cycle accepted");}catch(const v5::pp::Error&){++negative;}}
 std::cout<<"CONTEXTUAL_PP_CONTRACT_PASS positive="<<positive<<" negative="<<negative<<"\n";return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}}
