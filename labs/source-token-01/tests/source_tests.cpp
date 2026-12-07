#include "source_tokens.hpp"
#include <iostream>
#include <random>
using namespace v5::source;
unsigned positive=0,negative=0;
void require(bool x,const char* what){if(!x)throw std::runtime_error(what);++positive;}
template<class F> void reject(F f){try{f();}catch(const std::exception&){++negative;return;}throw std::runtime_error("expected failure");}
Blob tokenize(std::string s){Blob b;b.raw=std::move(s);lex(b);return b;}
void tokens(const Blob& b,std::initializer_list<std::string_view> expected){std::vector<std::string_view> actual;for(auto& t:b.tokens)actual.push_back(b.spelling(t));require(actual==std::vector<std::string_view>(expected),"token sequence mismatch");}
void put(const fs::path& p,std::string_view s){std::ofstream out(p,std::ios::binary);out.write(s.data(),static_cast<std::streamsize>(s.size()));out.close();if(!out)throw std::runtime_error("fixture write failed");}
struct Temp{fs::path path;Temp(){auto root=fs::temp_directory_path();for(int i=0;i<20;++i){path=root/("v5-source-test-"+std::to_string(std::random_device{}()));if(fs::create_directory(path))return;}throw std::runtime_error("cannot create scratch");}~Temp(){std::error_code e;fs::remove_all(path,e);}};
int main(){try{
    auto b=tokenize("#define F(x) x ## _a \\\r\n + 1\r\nstruct X : B { int &r; }; // comment\n");
    tokens(b,{"#","define","F","(","x",")","x","##","_a","+","1","\r\n","struct","X",":","B","{","int","&","r",";","}",";","\n"});
    require(b.tokens[0].flags==line_start,"BOL #");require(b.tokens[3].flags==0,"function macro adjacency");require(b.tokens[6].flags==space_before,"macro whitespace");require(b.tokens[12].flags==line_start,"struct BOL");require(b.locate(b.tokens[9].offset).line==2,"physical splice line");
    auto split=tokenize("\xef\xbb\xbf" "ab\\\ncd \\\r\n ef\r\n");tokens(split,{"abcd","ef","\r\n"});require(split.raw_span(split.tokens[0])==std::pair<u32,u32>{3,9},"split raw span");require(split.locate(0).column==4,"BOM column");require(split.locate(2).line==2,"split middle provenance");require(split.raw_span(split.tokens[1]).first==14,"second token raw start");
    auto c=tokenize("#include /*gap*/ <a//b.h>\n%:include \"x y.h\"\n#include NAME\n#define X /*a\nb*/ 2\nF/**/(1)\n//a\\\ncontinued\nA");
    tokens(c,{"#","include","<a//b.h>","\n","%:","include","\"x y.h\"","\n","#","include","NAME","\n","#","define","X","2","\n","F","(","1",")","\n","\n","A"});
    require(c.tokens[2].kind==Kind::header&&c.tokens[6].kind==Kind::header,"header tokens");require(c.tokens[18].flags==space_before,"comment whitespace");require(c.locate(c.tokens[15].offset).line==5,"block comment provenance");
    auto d=tokenize("0x1.fp+2 1'000 1e-3 .25 0xFFu u8\"a\\\"b\"_x L'c' a<=>b x->*m x>>=2 %:%: <::N\r");
    tokens(d,{"0x1.fp+2","1'000","1e-3",".25","0xFFu","u8\"a\\\"b\"_x","L'c'","a","<=>","b","x","->*","m","x",">>=","2","%:%:","<","::","N","\r"});
    require(d.tokens[0].kind==Kind::number&&d.tokens[5].kind==Kind::literal,"token kinds");
    tokens(tokenize(""),{});tokens(tokenize("\xef\xbb\xbf"),{});tokens(tokenize("\\\n\\\r\n"),{});tokens(tokenize("a\\\n\\\nb"),{"ab"});tokens(tokenize("a\rb\r\nc\n"),{"a","\r","b","\r\n","c","\n"});
    auto raw=tokenize("int A;\n");require(raw.logical.empty()&&raw.splices.empty(),"no copy for ordinary source");auto old_tokens=raw.tokens;lex(raw);require(raw.tokens==old_tokens,"repeat lex resets state");
    auto ends=tokenize("a\\\n ");require(ends.raw_span(ends.tokens[0])==std::pair<u32,u32>{0,1},"splice after token not part of token");
    for(auto s:{"/*oops","\"bad","'bad\n","R\"(a)\"","u8R\"(a)\"","\\u0041","@","#include <>\n","#include <oops\n","#include \"oops\n","\x01","\xc3\xa9"})reject([&]{tokenize(s);});
    reject([]{tokenize(std::string("a\0b",3));});
    try{tokenize("a\\\n @");throw std::runtime_error("expected offset error");}catch(const Error& e){require(e.offset==4,"physical error offset");}
    Temp t;put(t.path/"a.h","int A;\n");put(t.path/"b.h","int A;\n");put(t.path/"c.cpp","int B;\n");put(t.path/"empty.h","");put(t.path/"list.tsv","H\ta.h\r\nH\tb.h\nS\tc.cpp\nS\ta.h\nH\tempty.h\n");
    auto entries=manifest(t.path/"list.tsv");auto plain=acquire(t.path,entries,false,1);auto shared=acquire(t.path,entries,true,1);auto parallel=acquire(t.path,entries,true,8,0);
    require(plain.blobs.size()==4&&shared.blobs.size()==3,"dedup count");require(parallel.blobs.size()==3,"forced collision count");require(plain.files.size()==4&&plain.occurrences.size()==5,"files vs occurrences");require(shared.files[0].blob==shared.files[1].blob&&shared.files[0].path!=shared.files[1].path,"identity is not content");require(shared.occurrences[3].file==0&&shared.occurrences[3].role=='S',"repeated source context");require(plain.logical_tokens()==16,"logical tokens");
    require(equivalent(plain,shared)&&equivalent(plain,parallel),"exact store equivalence");require(digest(plain)==digest(shared)&&digest(shared)==digest(parallel),"digest equivalence");
    for(unsigned n:{1u,2u,4u,8u,16u})require(equivalent(plain,acquire(t.path,entries,true,n,0)),"worker/collision equivalence");
    reject([&]{acquire(t.path,{{'H',"../a.h"}},true,1);});reject([&]{acquire(t.path,{{'H',"./a.h"}},true,1);});reject([&]{acquire(t.path,{{'H',"missing.h"}},true,1);});reject([&]{acquire(t.path,{{'X',"a.h"}},true,1);});reject([&]{acquire(t.path,entries,true,0);});reject([&]{acquire(t.path,entries,true,65);});reject([&]{acquire(t.path,{},true,1);});
    put(t.path/"bad1.h","@");put(t.path/"bad2.h","/*");for(auto n:{1u,8u})try{acquire(t.path,{{'H',"bad2.h"},{'S',"bad1.h"}},true,n);throw std::logic_error("expected diagnostic");}catch(const std::runtime_error& e){require(std::string_view(e.what()).starts_with("bad2.h:0:"),"deterministic first lex error");}
    fs::create_directory(t.path/"space dir");auto unicode=fs::path(std::u8string(u8"file-тест.h"));put(t.path/"space dir"/unicode,"int N;\n");auto utf=acquire(t.path,{{'H',path_text(fs::path("space dir")/unicode)}},true,2);require(utf.logical_tokens()==4,"unicode path and spaces");
    put(t.path/"bad.tsv","X\ta.h\n");reject([&]{manifest(t.path/"bad.tsv");});put(t.path/"bad.tsv","");reject([&]{manifest(t.path/"bad.tsv");});
    std::cout<<"SOURCE_CONTRACT_PASS positive="<<positive<<" negative="<<negative<<"\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}}
