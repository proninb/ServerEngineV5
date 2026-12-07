#include "source_tokens.hpp"
#include <iomanip>
#include <iostream>
#include <memory>
using namespace v5::source;
void write(const fs::path& p,std::string_view s){std::ofstream f(p,std::ios::binary);f.write(s.data(),static_cast<std::streamsize>(s.size()));f.close();if(!f)throw std::runtime_error("fixture write failed");}
std::vector<Entry> generate(const fs::path& root,std::string_view name,unsigned n,unsigned width){
    if(!fs::create_directory(root))throw std::runtime_error("fixture directory must be new");
    std::vector<Entry> entries;
    for(unsigned i=0;i<n;++i){unsigned group=i;if(name=="repeated")group=i%8;else if(name=="mixed"&&i<n/2)group=i%8;
        std::string src="#define LINK(A,B) A ## B\r\n#include \"common.h\"\n";
        if(name=="near")src+="// unique provenance "+std::to_string(i)+"\n";
        else src+="// group "+std::to_string(group)+"\n";
        src+="struct T"+std::to_string(name=="near"?0:group)+" : Base {\n";
        for(unsigned j=0;j<width;++j){auto field=std::to_string(j);src+="  double V"+field+" = 1.25e-2; int& R"+field+" = root.A["+field+"]; /* gap */\n";}
        src+="};\n#define CALL(x) \\\n LINK(x,_ref)\nconst char* tag = u8\"text\";\n"; // token fixture, not semantic C++ oracle
        auto path="file-"+std::to_string(i)+(i%2?".cpp":".h");write(root/path,src);entries.push_back({i%2?'S':'H',path});
    }return entries;
}
struct Result {std::unique_ptr<Store> store;double total;u64 digest;double check;};
Result run(const fs::path& root,const std::vector<Entry>& entries,unsigned arm,unsigned workers){
    auto start=Clock::now();auto s=std::make_unique<Store>(acquire(root,entries,arm!=0,arm==2?workers:1));auto total=elapsed(start);start=Clock::now();auto d=digest(*s);return {std::move(s),total,d,elapsed(start)};
}
void bench_case(const fs::path& root,const std::vector<Entry>& entries,std::string_view name,unsigned rounds,unsigned workers){
    constexpr const char* arms[]={"per-file","exact","parallel"};
    for(unsigned r=0;r<=rounds;++r){
        std::unique_ptr<Store> reference;u64 expected=0;
        for(unsigned k=0;k<3;++k){unsigned a=(r+k)%3;auto x=run(root,entries,a,workers);auto& s=*x.store;
            auto compare=Clock::now();if(reference){if(expected!=x.digest||!equivalent(*reference,s))throw std::runtime_error("source/token/provenance mismatch");}else expected=x.digest;
            auto verify_ms=x.check+elapsed(compare);
            std::cout<<std::setprecision(12)<<"{\"case\":\""<<name<<"\",\"arm\":\""<<arms[a]<<"\",\"round\":"<<r<<",\"workers\":"<<(a==2?workers:1)
              <<",\"files\":"<<s.files.size()<<",\"occurrences\":"<<s.occurrences.size()<<",\"blobs\":"<<s.blobs.size()<<",\"read_bytes\":"<<s.metrics.read_bytes<<",\"hashed_bytes\":"<<s.metrics.hashed_bytes<<",\"compared_bytes\":"<<s.metrics.compared_bytes<<",\"raw_bytes\":"<<s.raw_bytes()<<",\"physical_tokens\":"<<s.token_count()<<",\"logical_tokens\":"<<s.logical_tokens()<<",\"storage_bytes\":"<<s.payload_bytes()<<",\"read_ms\":"<<s.metrics.read_ms<<",\"intern_ms\":"<<s.metrics.intern_ms<<",\"lex_ms\":"<<s.metrics.lex_ms<<",\"total_ms\":"<<x.total<<",\"verify_ms\":"<<verify_ms<<",\"digest\":\""<<std::hex<<x.digest<<std::dec<<"\",\"equivalent\":true}\n"<<std::flush;
            if(!reference)reference=std::move(x.store);
        }
    }
}
template<class Char> int entry(int argc,Char** argv){try{
    if(argc!=5&&argc!=6)throw std::runtime_error("usage: source_token_bench ROUNDS standard|large WORKERS NEW_SCRATCH or ROUNDS real WORKERS ROOT MANIFEST");
    unsigned rounds=static_cast<unsigned>(std::stoul(argv[1])),workers=static_cast<unsigned>(std::stoul(argv[3]));if(!rounds||rounds>30||!workers||workers>64)throw std::runtime_error("invalid rounds or workers");
    auto mode=path_text(fs::path(argv[2]));auto root=fs::path(argv[4]);
    if(mode=="real"&&argc==6){bench_case(root,manifest(fs::path(argv[5])),"real",rounds,workers);return 0;}
    if(argc!=5||(mode!="standard"&&mode!="large"))throw std::runtime_error("invalid mode");
    if(!fs::create_directory(root))throw std::runtime_error("scratch must be new");
    auto n=mode=="large"?3815u:512u,width=mode=="large"?48u:24u;
    for(auto name:{"unique","repeated","mixed","near"}){auto dir=root/name;auto entries=generate(dir,name,n,width);bench_case(dir,entries,name,rounds,workers);}
    return 0;
}catch(const std::exception& e){std::cerr<<"SOURCE_TOKEN_FAILED "<<e.what()<<"\n";return 1;}}

#if defined(_MSC_VER)
int wmain(int argc,wchar_t** argv){return entry(argc,argv);}
#else
int main(int argc,char** argv){return entry(argc,argv);}
#endif
