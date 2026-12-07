#pragma once
// Immutable raw-source and preprocessing-token layer. No macro expansion or semantic identity.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>
namespace v5::source {
namespace fs = std::filesystem;
using u32 = std::uint32_t;
using u64 = std::uint64_t;
using Clock = std::chrono::steady_clock;
inline double elapsed(Clock::time_point start) {return std::chrono::duration<double,std::milli>(Clock::now()-start).count();}
inline u32 narrow(std::size_t n) {if(n>=std::numeric_limits<u32>::max()) throw std::runtime_error("source/token limit exceeded");return static_cast<u32>(n);}
enum class Kind : std::uint16_t { identifier=1, number, literal, punct, newline, header };
inline constexpr std::uint16_t space_before=1, line_start=2;
struct Token { u32 offset, length; Kind kind; std::uint16_t flags; friend bool operator==(const Token&,const Token&)=default; };
static_assert(sizeof(Token)==12);
struct Splice { u32 logical, delta; friend bool operator==(const Splice&,const Splice&)=default; };
struct Location {u32 offset,line,column;};
struct Error : std::runtime_error {u32 offset; Error(u32 o,const std::string& s):std::runtime_error(s),offset(o){}};
struct Blob {
    std::string raw, logical; // logical is allocated only if BOM or splices present
    std::vector<Splice> splices;
    std::vector<u32> lines;
    std::vector<Token> tokens;
    std::string_view text() const {return splices.empty()?std::string_view(raw):std::string_view(logical);}
    std::string_view spelling(const Token& t) const {return text().substr(t.offset,t.length);}
    u32 physical(u32 pos) const {
        if(pos>text().size())throw std::out_of_range("logical offset");
        auto it=std::upper_bound(splices.begin(),splices.end(),pos,[](u32 p,const Splice& s){return p<s.logical;});
        return pos+(it==splices.begin()?0:(it-1)->delta);
    }
    Location locate(u32 pos) const {
        auto p=physical(pos);auto it=std::upper_bound(lines.begin(),lines.end(),p);
        if(it==lines.begin())throw std::logic_error("missing line index");
        return {p,narrow(static_cast<std::size_t>(it-lines.begin())),p-*(it-1)+1};
    }
    std::pair<u32,u32> raw_span(const Token& t) const {return {physical(t.offset),t.length?physical(t.offset+t.length-1)+1:physical(t.offset)};}
};
inline bool nl(char c){return c=='\n'||c=='\r';}
inline bool ws(char c){return c==' '||c=='\t'||c=='\v'||c=='\f';}
inline bool digit(char c){return c>='0'&&c<='9';}
inline bool alpha(char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_';}
inline bool ident(char c){return alpha(c)||digit(c);}
inline std::size_t newline_end(std::string_view s,std::size_t p){return p+1+(s[p]=='\r'&&p+1<s.size()&&s[p+1]=='\n');}
inline void prepare(Blob& b){
    const auto s=std::string_view(b.raw);
    if(s.size()>=std::numeric_limits<u32>::max())throw std::runtime_error("source too large for 32-bit offsets");
    b.logical.clear();b.splices.clear();b.tokens.clear();b.lines={0};
    for(std::size_t i=0;i<s.size();){
        auto c=static_cast<unsigned char>(s[i]);
        if(c==0 || (c<32&&!ws(s[i])&&!nl(s[i])) || c==127)throw Error(narrow(i),"unsupported control byte");
        if(nl(s[i])){i=newline_end(s,i);b.lines.push_back(narrow(i));}else ++i;
    }
    std::size_t start=s.starts_with("\xef\xbb\xbf")?3:0, segment=start, removed=start;
    if(start)b.splices.push_back({0,narrow(start)});
    for(std::size_t i=start;i+1<s.size();++i){
        if(s[i]=='\\'&&nl(s[i+1])){
            auto end=newline_end(s,i+1);b.logical.append(s.substr(segment,i-segment));removed+=end-i;
            b.splices.push_back({narrow(b.logical.size()),narrow(removed)});segment=end;i=end-1;
        }
    }
    if(!b.splices.empty())b.logical.append(s.substr(segment));
}
// The lexer intentionally rejects raw strings, non-ASCII identifiers and UCNs outside
// ordinary literal tokens; these require a fuller C++ translation-phase implementation.
inline void lex(Blob& b){
    prepare(b);auto s=b.text();std::size_t i=0;bool gap=false,bol=true;int directive=0;
    auto fail=[&](std::size_t p,const char* msg){throw Error(b.physical(narrow(p)),msg);};
    auto emit=[&](std::size_t start,Kind k){b.tokens.push_back({narrow(start),narrow(i-start),k,static_cast<std::uint16_t>((gap?space_before:0)|(bol?line_start:0))});gap=false;bol=false;};
    auto starts=[&](std::string_view t){return s.substr(i,t.size())==t;};
    constexpr std::string_view ops[]={"%:%:","<=>",">>=","<<=","->*","...","##","::",".*","->","++","--","<<",">>","<=",">=","==","!=","&&","||","*=","/=","%=","+=","-=","&=","^=","|=","<:",":>","<%","%>","%:"};
    while(i<s.size()){
        if(ws(s[i])){gap=true;++i;continue;}
        if(nl(s[i])){auto a=i;i=newline_end(s,i);emit(a,Kind::newline);bol=true;directive=0;continue;}
        // Header names are recognized only after an explicit #include directive.
        if(directive==2&&(s[i]=='<'||s[i]=='"')){auto a=i;char close=s[i++]=='<'?'>':'"';auto first=i;while(i<s.size()&&s[i]!=close&&!nl(s[i]))++i;if(i==s.size()||s[i]!=close||i==first)fail(a,"invalid header name");++i;emit(a,Kind::header);directive=0;continue;}
        if(starts("//")){i+=2;while(i<s.size()&&!nl(s[i]))++i;gap=true;continue;}
        if(starts("/*")){auto a=i;i+=2;auto end=s.find("*/",i);if(end==std::string_view::npos)fail(a,"unterminated block comment");i=end+2;gap=true;continue;}
        auto a=i; bool at_bol=bol;Kind kind=Kind::punct;
        if(starts("R\"")||starts("u8R\"")||starts("uR\"")||starts("UR\"")||starts("LR\""))fail(a,"raw string unsupported in 01A");
        std::size_t quote=i;
        if(starts("u8\"")||starts("u8'"))quote=i+2;
        else if(i+1<s.size()&&(s[i]=='L'||s[i]=='u'||s[i]=='U')&&(s[i+1]=='"'||s[i+1]=='\''))quote=i+1;
        if(s[quote]=='"'||s[quote]=='\''){
            char close=s[quote];i=quote+1;bool done=false;
            while(i<s.size()&&!nl(s[i])){char c=s[i++];if(c==close){done=true;break;}if(c=='\\'){if(i==s.size()||nl(s[i]))break;++i;}}
            if(!done)fail(a,"unterminated literal");
            if(i<s.size()&&alpha(s[i])){++i;while(i<s.size()&&ident(s[i]))++i;}
            kind=Kind::literal;
        }else if(alpha(s[i])){++i;while(i<s.size()&&ident(s[i]))++i;kind=Kind::identifier;}
        else if(digit(s[i])||(s[i]=='.'&&i+1<s.size()&&digit(s[i+1]))){
            ++i;while(i<s.size()){
                char c=s[i];if(ident(c)||c=='.'){++i;continue;}
                if(c=='\''&&i+1<s.size()&&ident(s[i+1])){i+=2;continue;}
                if((c=='+'||c=='-')&&(s[i-1]=='e'||s[i-1]=='E'||s[i-1]=='p'||s[i-1]=='P')){++i;continue;}break;
            }kind=Kind::number;
        }else {
            bool found=false;
            // C++ special case: <:: not followed by : or > starts with <.
            bool special=starts("<::")&&(i+3==s.size()||(s[i+3]!=':'&&s[i+3]!='>'));
            if(!special)for(auto op:ops)if(starts(op)){i+=op.size();found=true;break;}
            if(!found){if(std::string_view("{}[]()#;:?.~!+-*/%^&|=,<>").find(s[i])==std::string_view::npos)fail(a,"unsupported preprocessing character");++i;}
        }
        auto spelling=s.substr(a,i-a);emit(a,kind);
        if(at_bol&&kind==Kind::punct&&(spelling=="#"||spelling=="%:"))directive=1;
        else if(directive==1&&kind==Kind::identifier&&spelling=="include")directive=2;
        else directive=0;
    }
    narrow(b.tokens.size());
}
struct Entry {char role;std::string path;}; // H/S are caller-supplied root roles, not semantics
struct File {std::string path;u32 blob;};
struct Occurrence {u32 file;char role;};
struct Metrics {double read_ms=0,intern_ms=0,lex_ms=0;u64 read_bytes=0,hashed_bytes=0,compared_bytes=0;};
struct Store {
    std::vector<File> files;std::vector<Occurrence> occurrences;std::vector<Blob> blobs;Metrics metrics;
    u64 raw_bytes() const {u64 n=0;for(auto& b:blobs)n+=b.raw.size();return n;}
    u64 token_count() const {u64 n=0;for(auto& b:blobs)n+=b.tokens.size();return n;}
    u64 logical_tokens() const {u64 n=0;for(auto o:occurrences)n+=blobs[files[o.file].blob].tokens.size();return n;}
    u64 payload_bytes() const {u64 n=0;for(auto& b:blobs)n+=b.raw.capacity()+b.logical.capacity()+b.tokens.capacity()*sizeof(Token)+b.lines.capacity()*sizeof(u32)+b.splices.capacity()*sizeof(Splice);for(auto& f:files)n+=f.path.capacity();return n+files.capacity()*sizeof(File)+blobs.capacity()*sizeof(Blob)+occurrences.capacity()*sizeof(Occurrence);}
};
inline u64 hash_bytes(std::string_view s){u64 h=14695981039346656037ull;for(unsigned char c:s){h^=c;h*=1099511628211ull;}return h;}
inline std::string path_text(const fs::path& p){auto s=p.generic_u8string();return std::string(s.begin(),s.end());}
inline fs::path checked_path(const fs::path& root,std::string_view name){
    if(name.empty()||name.find('\0')!=std::string_view::npos||name.find('\\')!=std::string_view::npos||name.find(':')!=std::string_view::npos)throw std::runtime_error("invalid manifest path");
    auto relative=fs::path(std::u8string(name.begin(),name.end()));if(relative.is_absolute()||relative.has_root_path())throw std::runtime_error("absolute source path");
    for(auto& part:relative)if(part==".."||part==".")throw std::runtime_error("noncanonical source path");
    if(path_text(relative)!=name)throw std::runtime_error("noncanonical source spelling");
    auto actual=fs::canonical(root/relative);auto within=actual.lexically_relative(root);
    if(within.empty()||within.is_absolute()||*within.begin()==".."||!fs::is_regular_file(actual))throw std::runtime_error("source outside root or not a regular file");
    return actual;
}
inline std::string read_file(const fs::path& path){
    auto n=fs::file_size(path);if(n>=std::numeric_limits<u32>::max()||n>static_cast<std::uintmax_t>(std::numeric_limits<std::streamsize>::max()))throw std::runtime_error("source too large");
    auto stamp=fs::last_write_time(path);std::ifstream in(path,std::ios::binary);if(!in)throw std::runtime_error("cannot open source");
    std::string data(static_cast<std::size_t>(n),'\0');if(n&&!in.read(data.data(),static_cast<std::streamsize>(n)))throw std::runtime_error("short source read");
    if(in.peek()!=std::char_traits<char>::eof()||in.bad()||fs::file_size(path)!=n||fs::last_write_time(path)!=stamp)throw std::runtime_error("source changed during read");
    return data;
}
inline std::vector<Entry> manifest(const fs::path& p){
    auto data=read_file(p);std::vector<Entry> result;std::size_t i=0;
    if(data.starts_with("\xef\xbb\xbf"))i=3;
    while(i<data.size()){auto end=data.find('\n',i);if(end==std::string::npos)end=data.size();auto line=std::string_view(data).substr(i,end-i);if(line.ends_with('\r'))line.remove_suffix(1);i=end==data.size()?end:end+1;
        if(line.empty())continue;
        if(line.size()<3||(line[0]!='H'&&line[0]!='S')||line[1]!='\t'||line.substr(2).find('\t')!=std::string_view::npos)throw std::runtime_error("manifest requires H or S, TAB, relative UTF-8 path");
        result.push_back({line[0],std::string(line.substr(2))});
    }if(result.empty())throw std::runtime_error("empty source manifest");return result;
}
// Exact bytes, not hash identity. Hash mask is a test hook for collision coverage.
inline Store acquire(const fs::path& root_path,const std::vector<Entry>& entries,bool intern,unsigned workers,u64 hash_mask=~u64{0}){
    if(entries.empty()||!workers||workers>64)throw std::runtime_error("invalid acquisition configuration");
    auto root=fs::canonical(root_path);Store result;std::unordered_map<std::string,u32> paths;std::unordered_map<u64,std::vector<u32>> hashes;
    result.files.reserve(entries.size());result.occurrences.reserve(entries.size());
    for(auto& e:entries){
        if(e.role!='H'&&e.role!='S')throw std::runtime_error("invalid source role");
        auto existing=paths.find(e.path);
        if(existing!=paths.end()){result.occurrences.push_back({existing->second,e.role});continue;}
        std::string data;auto t=Clock::now();try{data=read_file(checked_path(root,e.path));}catch(const std::exception& ex){throw std::runtime_error(e.path+": "+ex.what());}
        result.metrics.read_ms+=elapsed(t);result.metrics.read_bytes+=data.size();t=Clock::now();u32 b=narrow(result.blobs.size());
        if(intern){result.metrics.hashed_bytes+=data.size();auto h=hash_bytes(data)&hash_mask;auto& candidates=hashes[h];for(auto x:candidates){auto& old=result.blobs[x].raw;if(old.size()==data.size()){result.metrics.compared_bytes+=data.size();if(old==data){b=x;break;}}}if(b==result.blobs.size())candidates.push_back(b);}
        if(b==result.blobs.size()){Blob blob;blob.raw=std::move(data);result.blobs.push_back(std::move(blob));}
        auto f=narrow(result.files.size());paths.emplace(e.path,f);result.files.push_back({e.path,b});result.occurrences.push_back({f,e.role});result.metrics.intern_ms+=elapsed(t);
    }
    auto start=Clock::now();std::vector<std::exception_ptr> errors(result.blobs.size());std::atomic<std::size_t> next{0};
    auto work=[&]{for(;;){auto i=next.fetch_add(1,std::memory_order_relaxed);if(i>=result.blobs.size())return;try{lex(result.blobs[i]);}catch(...){errors[i]=std::current_exception();}}};
    if(workers==1)work();else{std::vector<std::jthread> threads;auto n=std::min<std::size_t>(workers,result.blobs.size());threads.reserve(n);for(std::size_t i=0;i<n;++i)threads.emplace_back(work);}
    result.metrics.lex_ms=elapsed(start);
    // Ordered diagnostics irrespective of scheduling or interning.
    for(auto& f:result.files)if(errors[f.blob]){try{std::rethrow_exception(errors[f.blob]);}catch(const Error& e){throw std::runtime_error(f.path+":"+std::to_string(e.offset)+": "+e.what());}catch(const std::exception& e){throw std::runtime_error(f.path+": "+e.what());}}
    return result;
}
struct Digest {u64 value=14695981039346656037ull;void byte(unsigned char c){value^=c;value*=1099511628211ull;}void word(u64 x){for(unsigned i=0;i<8;++i){byte(static_cast<unsigned char>(x));x>>=8;}}void text(std::string_view s){word(s.size());for(unsigned char c:s)byte(c);}};
inline u64 digest(const Store& s){Digest d;d.word(s.occurrences.size());for(auto o:s.occurrences){auto& f=s.files.at(o.file);auto& b=s.blobs.at(f.blob);d.word(o.file);d.byte(static_cast<unsigned char>(o.role));d.text(f.path);d.text(b.raw);d.word(b.tokens.size());for(auto& t:b.tokens){d.word(t.offset);d.word(t.length);d.word(static_cast<unsigned>(t.kind));d.word(t.flags);auto [a,z]=b.raw_span(t);d.word(a);d.word(z);d.text(b.spelling(t));}}return d.value;}
inline bool equivalent(const Store& a,const Store& b){if(a.files.size()!=b.files.size()||a.occurrences.size()!=b.occurrences.size())return false;for(std::size_t i=0;i<a.files.size();++i){auto& f=a.files[i];auto& g=b.files[i];auto& x=a.blobs[f.blob];auto& y=b.blobs[g.blob];if(f.path!=g.path||x.raw!=y.raw||x.logical!=y.logical||x.splices!=y.splices||x.lines!=y.lines||x.tokens!=y.tokens)return false;}for(std::size_t i=0;i<a.occurrences.size();++i)if(a.occurrences[i].file!=b.occurrences[i].file||a.occurrences[i].role!=b.occurrences[i].role)return false;return true;}
}
