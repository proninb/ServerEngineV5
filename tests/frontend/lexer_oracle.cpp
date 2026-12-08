// Compile independently against the exact V4 compact scanner and V5 scanner.
#include "project/frontend/lexer.hpp"
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
namespace {
using namespace cw::server;
struct digest {std::uint64_t h=14695981039346656037ull;void byte(unsigned char b){h^=b;h*=1099511628211ull;}void word(std::uint64_t v){for(unsigned i=0;i<8;++i){byte(static_cast<unsigned char>(v));v>>=8;}}void text(std::string_view v){word(v.size());for(unsigned char c:v)byte(c);}};
void check(std::string_view name,std::string_view text,bool detailed){
    lexical_stream out;lexical_error error;const auto status=lexer::tokenize(file_id{1},text,out,&error);digest d;d.text(text);for(auto w:out.words())d.word(w);for(auto a:out.directives()){d.word(a.word_offset);d.word(a.source_base);}
    std::cout<<std::quoted(std::string(name))<<' '<<static_cast<int>(status)<<' '<<static_cast<unsigned>(error.reason)<<' '<<error.offset<<' '<<error.length<<' '<<out.token_count()<<' '<<out.word_count()<<' '<<out.directive_count()<<' '<<std::hex<<d.h<<std::dec;
    if(detailed){for(auto w:out.words())std::cout<<' '<<w;std::cout<<" |";for(auto a:out.directives())std::cout<<' '<<a.word_offset<<':'<<a.source_base;}
    std::cout<<'\n';
}
void fixtures(){
    const std::vector<std::string> cases={"","int x = 0;\r\n","struct X : B { const int& a; char name[32]; };","a and b or not c; x >>= 2; <=> :: ->* ...","#include \"a.h\"\n#include <x/y.h>\n","#define A B\n#undef A\n#ifdef __cplusplus\n#else\n#endif\n","#if defined(X)\n#error bad\n#elif X\n#pragma once\n#line 5\n#unknown a\n","#include M\n#include \"\"\n","#include <bad\n","/* bad","\"bad\n","'bad","R\"tag(raw\ntext)tag\"","u8R\"(abc)\" L'X' u\"ABC\" U'Z'","R\"delimiter(bad","abc\\\nxyz","\"a\\\nb\"","\xEF\xBB\xBF" "int x;","\xC3\xA9","// comment\r\n/* other */x","#define A\r#define B\r\n#define C","0xAB 1.5e-3 1'234 0x1p+3 .5","%:define X\n<: :> <% %> %:%:","@","#","\0",std::string("a\0b",3),"#define A B /*\ncomment*/\n","#include \"a.h\" trailing\n",std::string(70000,' ')+"x", "\""+std::string(400,'a')+"\"", "#define A "+std::string(70000,' ')+"B\n"};
    for(std::size_t i=0;i<cases.size();++i)check("fixture-"+std::to_string(i),cases[i],true);
    // Deterministic byte-level fuzz: exact acceptance, source range, words and anchors.
    std::uint32_t seed=0x92ca410du;const auto rng=[&](){seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;return seed;};
    for(unsigned i=0;i<1024;++i){std::string s;const auto n=rng()%96;for(unsigned j=0;j<n;++j)s.push_back(static_cast<char>(rng()%128));check("fuzz-"+std::to_string(i),s,true);}
}
void paths(const std::filesystem::path& list){std::ifstream in(list,std::ios::binary);if(!in)throw std::runtime_error("path list read");std::string name;while(in>>std::quoted(name)){std::ifstream f(std::filesystem::path(std::u8string(name.begin(),name.end())),std::ios::binary);if(!f)throw std::runtime_error("cannot open "+name);std::string data((std::istreambuf_iterator<char>(f)),{});if(f.bad())throw std::runtime_error("read failed");check(name,data,false);}if(!in.eof())throw std::runtime_error("path list malformed");}
}
int main(int argc,char** argv){try{if(argc==1)fixtures();else if(argc==2)paths(std::filesystem::path(std::u8string(std::string_view(argv[1]).begin(),std::string_view(argv[1]).end())));else return 2;return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
