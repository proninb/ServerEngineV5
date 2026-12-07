#pragma once
// Scoped C++ preprocessing, using immutable 01A tokens. No semantic cache.
#include "source_tokens.hpp"
#include <charconv>
#include <deque>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <sstream>
#include <tuple>
namespace v5::pp {
using namespace v5::source;
constexpr u32 generated = std::numeric_limits<u32>::max();
struct Ref {u32 occurrence, token, trace; friend bool operator==(const Ref&,const Ref&)=default;};
struct Run {Ref first;u32 count;};
struct Invocation {u32 file,parent;Ref include_site;};
// Trace 0 means raw. Each trace retains invocation, definition and optional
// argument history. Source occurrences are distinct even for shared blobs.
struct Trace {Ref call,definition;u32 argument;};
struct Event {Ref site;u32 kind,subject;}; // 1 define/redefine, 2 undef, 3 include, 4 once, 5 branch, 6 endif
struct Generated {std::string text;Kind kind;std::uint16_t flags;std::vector<Ref> operands;};
struct Output {
    bool compact;std::vector<Ref> dense;std::vector<Run> runs;u64 count=0;
    explicit Output(bool c):compact(c){}
    void push(Ref r){++count;if(!compact){dense.push_back(r);return;}if(!runs.empty()){auto& a=runs.back();if(a.first.occurrence==r.occurrence&&a.first.trace==r.trace&&u64(a.first.token)+a.count==r.token&&a.count<generated-1){++a.count;return;}}runs.push_back({r,1});}
    template<class F> void visit(F f) const {if(!compact){for(auto r:dense)f(r);}else for(auto a:runs)for(u32 i=0;i<a.count;++i){auto r=a.first;r.token+=i;f(r);}}
    u64 bytes() const{return dense.capacity()*sizeof(Ref)+runs.capacity()*sizeof(Run);}
};
struct Work {Ref ref;std::vector<u32> hidden;bool space=false;};
struct Macro {u32 id;Ref definition;bool function=false,variadic=false;std::vector<std::string> params;std::vector<Ref> body;};
struct Limits {u64 steps=100000000,output=50000000;unsigned include_depth=128, expansion_depth=128;};
struct Error : std::runtime_error {using std::runtime_error::runtime_error;};
struct Result {
    const Store& store;Output output;std::vector<Invocation> occurrences;std::vector<Trace> traces{{}};std::vector<Event> events;std::vector<Generated> synthetic;
    u64 expansions=0,steps=0;
    explicit Result(const Store& s,bool compact):store(s),output(compact){}
    const Blob& blob(Ref r) const{return store.blobs.at(store.files.at(occurrences.at(r.occurrence).file).blob);}
    std::string_view text(Ref r) const{return r.occurrence==generated?std::string_view(synthetic.at(r.token).text):blob(r).spelling(blob(r).tokens.at(r.token));}
    Kind kind(Ref r) const{return r.occurrence==generated?synthetic.at(r.token).kind:blob(r).tokens.at(r.token).kind;}
    std::uint16_t flags(Ref r) const{return r.occurrence==generated?synthetic.at(r.token).flags:blob(r).tokens.at(r.token).flags;}
    Ref make(std::string text,Kind kind,std::uint16_t flags=0,u32 trace=0,std::vector<Ref> operands={}){auto n=narrow(synthetic.size());synthetic.push_back({std::move(text),kind,flags,std::move(operands)});return {generated,n,trace};}
    u64 bytes() const {u64 n=output.bytes()+occurrences.capacity()*sizeof(Invocation)+traces.capacity()*sizeof(Trace)+events.capacity()*sizeof(Event)+synthetic.capacity()*sizeof(Generated);for(auto& g:synthetic)n+=g.text.capacity()+g.operands.capacity()*sizeof(Ref);return n;}
    std::string location(Ref r) const {if(r.occurrence==generated){if(r.trace&&r.trace<traces.size())return location(traces[r.trace].call);return "generated";}auto& f=store.files.at(occurrences.at(r.occurrence).file);auto& b=store.blobs.at(f.blob);auto l=b.locate(b.tokens.at(r.token).offset);return f.path+":"+std::to_string(l.line)+":"+std::to_string(l.column);}
    u64 digest() const {Digest d;auto ref=[&](Ref r){d.word(r.occurrence);d.word(r.token);d.word(r.trace);};d.word(occurrences.size());for(auto o:occurrences){d.word(o.file);d.word(o.parent);ref(o.include_site);}d.word(traces.size());for(auto t:traces){ref(t.call);ref(t.definition);d.word(t.argument);}d.word(events.size());for(auto e:events){ref(e.site);d.word(e.kind);d.word(e.subject);}d.word(synthetic.size());for(auto& g:synthetic){d.text(g.text);d.word(static_cast<unsigned>(g.kind));d.word(g.flags);d.word(g.operands.size());for(auto r:g.operands)ref(r);}d.word(output.count);output.visit([&](Ref r){ref(r);d.word(static_cast<unsigned>(kind(r)));d.text(text(r));});return d.value;}
};
inline std::vector<u32> merge(std::vector<u32> a,const std::vector<u32>& b){for(auto x:b)if(std::find(a.begin(),a.end(),x)==a.end())a.push_back(x);return a;}
inline std::vector<u32> intersect(const std::vector<u32>& a,const std::vector<u32>& b){std::vector<u32> z;for(auto x:a)if(std::find(b.begin(),b.end(),x)!=b.end())z.push_back(x);return z;}
// Signed 64-bit expression subset. Reject unsigned suffixes, overflow, shifts,
// bitwise and ternary instead of guessing C++ integer semantics.
class Expression {
    const Result& result;const std::vector<Ref>& tokens;std::size_t pos=0;
    using I=std::int64_t;static constexpr I lo=std::numeric_limits<I>::min(),hi=std::numeric_limits<I>::max();
    bool take(std::string_view s){if(pos<tokens.size()&&result.text(tokens[pos])==s){++pos;return true;}return false;}
    [[noreturn]] void fail(const char* msg) const{throw Error((pos<tokens.size()?result.location(tokens[pos])+": ":std::string{})+msg);}
    I primary(bool eval){if(take("(")){auto v=logical_or(eval);if(!take(")"))fail("expected ) in #if");return v;}if(pos==tokens.size())fail("missing #if operand");auto r=tokens[pos++];if(result.kind(r)==Kind::identifier){auto s=result.text(r);if(s=="and"||s=="or"||s=="not"||s=="xor"||s=="bitand"||s=="bitor"||s=="compl"||s=="not_eq"||s=="and_eq"||s=="or_eq"||s=="xor_eq")fail("alternative operator unsupported");return s=="true"&&eval?1:0;}if(result.kind(r)!=Kind::number)fail("unsupported #if operand");std::string s(result.text(r));s.erase(std::remove(s.begin(),s.end(),'\''),s.end());int base=10;std::size_t start=0;if(s.starts_with("0x")||s.starts_with("0X")){base=16;start=2;}else if(s.starts_with("0b")||s.starts_with("0B")){base=2;start=2;}else if(s.size()>1&&s[0]=='0'){base=8;start=1;}I v=0;auto [p,e]=std::from_chars(s.data()+start,s.data()+s.size(),v,base);if(e!=std::errc{}||p!=s.data()+s.size())fail("unsupported or out-of-range #if integer");return eval?v:0;}
    I unary(bool e){if(take("!")){auto v=unary(e);return e&&!v;}if(take("+"))return unary(e);if(take("-")){auto v=unary(e);if(e&&v==lo)fail("#if overflow");return e?-v:0;}return primary(e);}
    I mul(bool e){auto a=unary(e);for(;;){if(take("*")){auto b=unary(e);if(e){if((a>0&&((b>0&&a>hi/b)||(b<0&&b<lo/a)))||(a<0&&((b>0&&a<lo/b)||(b<0&&a<hi/b))))fail("#if overflow");a*=b;}}else if(take("/")){auto b=unary(e);if(e){if(!b||(a==lo&&b==-1))fail("#if division error");a/=b;}}else if(take("%")){auto b=unary(e);if(e){if(!b||(a==lo&&b==-1))fail("#if remainder error");a%=b;}}else return a;}}
    I add(bool e){auto a=mul(e);for(;;){if(take("+")){auto b=mul(e);if(e){if((b>0&&a>hi-b)||(b<0&&a<lo-b))fail("#if overflow");a+=b;}}else if(take("-")){auto b=mul(e);if(e){if((b<0&&a>hi+b)||(b>0&&a<lo+b))fail("#if overflow");a-=b;}}else return a;}}
    I compare(bool e){auto a=add(e);for(;;){if(take("<")){auto b=add(e);a=e&&a<b;}else if(take(">")){auto b=add(e);a=e&&a>b;}else if(take("<=")){auto b=add(e);a=e&&a<=b;}else if(take(">=")){auto b=add(e);a=e&&a>=b;}else return a;}}
    I equal(bool e){auto a=compare(e);for(;;){if(take("==")){auto b=compare(e);a=e&&a==b;}else if(take("!=")){auto b=compare(e);a=e&&a!=b;}else return a;}}
    I logical_and(bool e){auto a=equal(e);while(take("&&")){auto b=equal(e&&a);a=e&&a&&b;}return a;}
    I logical_or(bool e){auto a=logical_and(e);while(take("||")){auto b=logical_and(e&&!a);a=e&&(a||b);}return a;}
public:Expression(const Result& r,const std::vector<Ref>& t):result(r),tokens(t){}bool run(){if(tokens.size()>512)fail("#if expression token limit");auto v=logical_or(true);if(pos!=tokens.size())fail("unsupported #if operator");return v!=0;}
};
// ServerEngine roots use the project macro environment, not host compiler builtins.
// Only definedness of __cplusplus is relaxed; unsupported value expansion stays fail-closed.
enum class ContextPolicy { strict, serverengine };
// Shared immutable index, valid while the associated Store is alive and frozen.
class FileCatalogIndex {
    const Store& source;
    std::map<std::string,u32,std::less<>> paths;
public:
    explicit FileCatalogIndex(const Store& s):source(s){
        for(std::size_t i=0;i<s.files.size();++i)
            if(!paths.emplace(s.files[i].path,narrow(i)).second)throw Error("duplicate catalog path");
    }
    FileCatalogIndex(Store&&)=delete;
    FileCatalogIndex(const Store&&)=delete;
    const Store& store() const noexcept{return source;}
    u32 find(std::string_view name) const {auto it=paths.find(name);return it==paths.end()?generated:it->second;}
    std::size_t size() const noexcept{return paths.size();}
};
class Processor {
    Result result;Limits limits;ContextPolicy policy;std::map<std::string,Macro,std::less<>> macros;std::optional<FileCatalogIndex> owned_files;const FileCatalogIndex* shared_files=nullptr;std::set<u32> once;u32 next_macro=1;
    const FileCatalogIndex& catalog() const noexcept{return shared_files?*shared_files:*owned_files;}
    std::string_view txt(Ref r) const{return result.text(r);}
    bool is(Ref r,std::string_view s)const{return txt(r)==s;}
    bool spaced(Ref r)const{return (result.flags(r)&(space_before|line_start))!=0;}
    [[noreturn]] void fail(Ref r,const std::string& s)const{throw Error(result.location(r)+": "+s);}
    void step(Ref r){if(++result.steps>limits.steps)fail(r,"preprocessor step budget exceeded");}
    static bool unsupported_builtin(std::string_view s){return s=="__FILE__"||s=="__LINE__"||s=="__COUNTER__"||s=="__DATE__"||s=="__TIME__"||s=="__TIMESTAMP__"||s=="__has_include"||s=="__has_cpp_attribute"||s=="__VA_OPT__"||s=="_Pragma"||s=="__pragma";}
    u32 trace(Ref call,Ref def,u32 argument=0){auto id=narrow(result.traces.size());result.traces.push_back({call,def,argument});return id;}
    Work applied(Work w,const std::vector<u32>& hidden,u32 t,Ref call,Ref def){w.hidden=merge(std::move(w.hidden),hidden);w.ref.trace=w.ref.trace?trace(call,def,w.ref.trace):t;return w;}
    std::vector<Work> expand(std::vector<Work> input,unsigned depth){
        if(depth>limits.expansion_depth)throw Error("macro expansion depth exceeded");
        std::deque<Work> queue(std::make_move_iterator(input.begin()),std::make_move_iterator(input.end()));std::vector<Work> out;
        auto pop=[&](){auto w=std::move(queue.front());queue.pop_front();return w;};
        while(!queue.empty()){
            Work w=pop();step(w.ref);auto name=txt(w.ref);if(result.kind(w.ref)==Kind::identifier&&(unsupported_builtin(name)||name=="__VA_ARGS__"))fail(w.ref,"unsupported context builtin: "+std::string(name));
            auto it=result.kind(w.ref)==Kind::identifier?macros.find(name):macros.end();if(it==macros.end()&&result.kind(w.ref)==Kind::identifier&&name=="__cplusplus")fail(w.ref,"__cplusplus requires explicit context definition");if(it==macros.end()||std::find(w.hidden.begin(),w.hidden.end(),it->second.id)!=w.hidden.end()||(it->second.function&&(queue.empty()||!is(queue.front().ref,"(")))){out.push_back(std::move(w));continue;}
            const Macro& m=it->second;std::vector<std::vector<Work>> args;std::vector<Work> commas;auto hidden=w.hidden;
            if(m.function){pop();args.emplace_back();unsigned nesting=0;bool closed=false;while(!queue.empty()){auto a=pop();step(a.ref);if(is(a.ref,")")&&!nesting){hidden=intersect(hidden,a.hidden);closed=true;break;}if(is(a.ref,",")&&!nesting){commas.push_back(std::move(a));args.emplace_back();continue;}if(is(a.ref,"("))++nesting;else if(is(a.ref,")"))--nesting;args.back().push_back(std::move(a));}if(!closed)fail(w.ref,"unterminated macro invocation");if(m.params.empty()&&args.size()==1&&args[0].empty())args.clear();if(m.variadic){auto fixed=m.params.size()-1;if(args.size()<fixed)fail(w.ref,"too few macro arguments");if(args.size()==fixed)args.emplace_back();while(args.size()>m.params.size()){auto idx=m.params.size()-1;args[idx].push_back(std::move(commas[idx]));args[idx].insert(args[idx].end(),std::make_move_iterator(args[idx+1].begin()),std::make_move_iterator(args[idx+1].end()));args.erase(args.begin()+idx+1);commas.erase(commas.begin()+idx);}}if(args.size()!=m.params.size())fail(w.ref,"macro argument count mismatch");}
            hidden.push_back(m.id);auto t=trace(w.ref,m.definition);++result.expansions;
            auto param=[&](Ref r)->std::size_t{auto p=std::find(m.params.begin(),m.params.end(),txt(r));return static_cast<std::size_t>(p-m.params.begin());};
            std::vector<std::vector<Work>> expanded(args.size());std::vector<bool> ready(args.size());
            std::vector<Work> replacement;bool paste=false;
            for(std::size_t i=0;i<m.body.size();++i){auto r=m.body[i];step(r);if(is(r,"##")||is(r,"%:%:")){paste=true;continue;}std::vector<Work> part;
                if(is(r,"#")||is(r,"%:")){if(!m.function||i+1==m.body.size())fail(r,"invalid stringification");auto p=param(m.body[++i]);if(p==args.size())fail(r,"# requires a parameter");std::string s="\"";std::vector<Ref> operands;bool first=true;for(auto a:args[p]){operands.push_back(a.ref);if(!first&&a.space)s+=' ';first=false;for(char c:txt(a.ref)){if(c=='\\'||c=='\"')s+='\\';s+=c;}}s+='\"';part.push_back({result.make(std::move(s),Kind::literal,result.flags(r),t,std::move(operands)),hidden,spaced(r)});}
                else {auto p=param(r);if(p<args.size()){bool raw=paste||(i+1<m.body.size()&&(is(m.body[i+1],"##")||is(m.body[i+1],"%:%:")));if(!raw&&!ready[p]){expanded[p]=expand(args[p],depth+1);ready[p]=true;}for(auto a:raw?args[p]:expanded[p]){step(a.ref);part.push_back(applied(std::move(a),hidden,t,w.ref,m.definition));}}else part.push_back(applied({r,{},spaced(r)},hidden,t,w.ref,m.definition));if(!part.empty())part.front().space=spaced(r);}
                if(paste){ // Empty paste operands (placemarkers) are deliberately unsupported.
                    if(replacement.empty()||part.empty())fail(r,"empty ## operand unsupported");
                    auto left=std::move(replacement.back());replacement.pop_back();auto right=std::move(part.front());std::string s(txt(left.ref));s+=txt(right.ref);Blob b;b.raw=s;try{lex(b);}catch(const std::exception&){fail(r,"invalid token paste");}if(b.tokens.size()!=1||b.tokens[0].length!=s.size()||b.tokens[0].kind==Kind::newline)fail(r,"## must produce exactly one token");replacement.push_back({result.make(std::move(s),b.tokens[0].kind,result.flags(left.ref),t,{left.ref,right.ref}),merge(intersect(left.hidden,right.hidden),hidden),left.space});part.erase(part.begin());paste=false;
                }else if(part.empty()&&i+1<m.body.size()&&(is(m.body[i+1],"##")||is(m.body[i+1],"%:%:")))fail(r,"empty ## operand unsupported");
                replacement.insert(replacement.end(),std::make_move_iterator(part.begin()),std::make_move_iterator(part.end()));
            }
            if(paste)fail(w.ref,"trailing ##");
            if(!replacement.empty())replacement.front().space=w.space;
            for(auto j=replacement.rbegin();j!=replacement.rend();++j)queue.push_front(std::move(*j));
        }return out;
    }
    std::vector<Ref> expanded(std::span<const Ref> refs){std::vector<Work> w;w.reserve(refs.size());for(auto r:refs)w.push_back({r,{},spaced(r)});auto a=expand(std::move(w),0);std::vector<Ref> out;out.reserve(a.size());for(auto& x:a)out.push_back(x.ref);return out;}
    bool defined(Ref r){if(result.kind(r)!=Kind::identifier)fail(r,"expected macro name");if(unsupported_builtin(txt(r))||(policy==ContextPolicy::strict&&is(r,"__cplusplus")&&!macros.contains(txt(r))))fail(r,"unsupported or unconfigured builtin in conditional");return macros.contains(txt(r));}
    bool condition(std::span<const Ref> refs){std::vector<Ref> a;for(std::size_t i=0;i<refs.size();++i){auto r=refs[i];if(!is(r,"defined")){a.push_back(r);continue;}if(++i==refs.size())fail(r,"missing defined operand");bool par=is(refs[i],"(");if(par&&++i==refs.size())fail(r,"missing defined operand");bool value=defined(refs[i]);if(par&&(++i==refs.size()||!is(refs[i],")")))fail(r,"missing defined )");a.push_back(result.make(value?"1":"0",Kind::number,0,0,{r,refs[i-(par?1:0)]}));}auto x=expanded(a);for(auto r:x)if(is(r,"defined"))fail(r,"macro-generated defined unsupported");return Expression(result,x).run();}
    void define(std::span<const Ref> a){if(a.empty())throw Error("missing macro name");auto name=a[0];if(result.kind(name)!=Kind::identifier||unsupported_builtin(txt(name))||is(name,"defined")||is(name,"__VA_ARGS__"))fail(name,"invalid macro name");Macro m{};m.id=next_macro++;m.definition=name;std::size_t i=1;
        if(i<a.size()&&is(a[i],"(")&&!(result.flags(a[i])&space_before)){m.function=true;++i;if(i==a.size())fail(name,"unterminated macro parameter list");while(!is(a[i],")")){if(is(a[i],"...")){m.variadic=true;m.params.push_back("__VA_ARGS__");if(++i==a.size()||!is(a[i],")"))fail(name,"variadic parameter must be last");break;}if(result.kind(a[i])!=Kind::identifier||is(a[i],"__VA_ARGS__")||is(a[i],"__VA_OPT__"))fail(a[i],"invalid macro parameter");std::string p(txt(a[i]));if(std::find(m.params.begin(),m.params.end(),p)!=m.params.end())fail(a[i],"duplicate parameter");m.params.push_back(std::move(p));if(++i==a.size())fail(name,"unterminated macro parameter list");if(is(a[i],")"))break;if(!is(a[i],",")||++i==a.size()||is(a[i],")"))fail(name,"invalid macro parameter list");}++i;}
        m.body.assign(a.begin()+i,a.end());for(std::size_t j=0;j<m.body.size();++j){auto r=m.body[j];if(is(r,"##")||is(r,"%:%:")){if(!j||j+1==m.body.size()||is(m.body[j-1],"##")||is(m.body[j-1],"%:%:"))fail(r,"invalid ## position");}if(is(r,"#")||is(r,"%:")){if(!m.function||j+1==m.body.size()||std::find(m.params.begin(),m.params.end(),txt(m.body[j+1]))==m.params.end())fail(r,"unsupported # in replacement");}if(is(r,"__VA_ARGS__")&&!m.variadic)fail(r,"__VA_ARGS__ outside variadic macro");if(is(r,"__VA_OPT__"))fail(r,"__VA_OPT__ unsupported");}
        auto it=macros.find(txt(name));if(it!=macros.end()){auto& old=it->second;bool same=old.function==m.function&&old.variadic==m.variadic&&old.params==m.params&&old.body.size()==m.body.size();for(std::size_t j=0;same&&j<m.body.size();++j)same=txt(old.body[j])==txt(m.body[j])&&(!j||bool(result.flags(old.body[j])&space_before)==bool(result.flags(m.body[j])&space_before));if(!same)fail(name,"incompatible macro redefinition");result.events.push_back({name,1,old.id});return;}result.events.push_back({name,1,m.id});macros.emplace(std::string(txt(name)),std::move(m));
    }
    u32 include_file(u32 from,std::span<const Ref> a,Ref site){auto x=expanded(a);if(x.empty())fail(site,"missing include operand");std::string path;bool quoted=false;auto s=txt(x[0]);if(x.size()==1&&s.size()>=2&&((s.front()=='\"'&&s.back()=='\"')||(s.front()=='<'&&s.back()=='>'))){quoted=s.front()=='\"';path=s.substr(1,s.size()-2);}else if(x.size()>=3&&is(x.front(),"<")&&is(x.back(),">")){for(std::size_t i=1;i+1<x.size();++i){if(result.flags(x[i])&space_before)fail(site,"whitespace in expanded angle include unsupported");path+=txt(x[i]);}}else fail(site,"unsupported include operand");if(path.empty()||path.find('\\')!=std::string::npos||path.find(':')!=std::string::npos||path.front()=='/')fail(site,"include must be catalog-relative");
        auto resolve=[&](fs::path p)->u32{p=p.lexically_normal();auto n=path_text(p);if(p.is_absolute()||n==".."||n.starts_with("../"))return generated;return catalog().find(n);};auto p=fs::path(std::u8string(path.begin(),path.end()));u32 f=generated;
        // ServerEngine project audit currently admits only empty configured include
        // directories. V4's quoted local-first and angled local-last searches
        // therefore both reduce to the including file's directory. Do not silently
        // add the catalog root as a search directory. Strict 01B keeps its policy.
        auto local=[&](){const auto& name=result.store.files[from].path;return resolve(fs::path(std::u8string(name.begin(),name.end())).parent_path()/p);};
        if(quoted||policy==ContextPolicy::serverengine)f=local();
        if(f==generated&&policy==ContextPolicy::strict)f=resolve(p);
        if(f==generated)fail(site,"include not in supplied catalog: "+path+" ("+(quoted?"quoted":"angled")+"; from "+result.store.files[from].path+")");
        return f;
    }
    void file(u32 f,u32 parent,Ref site,unsigned depth){if(once.contains(f))return;if(depth>limits.include_depth)throw Error("include depth exceeded: "+result.store.files[f].path);u32 occ=narrow(result.occurrences.size());result.occurrences.push_back({f,parent,site});auto& b=result.store.blobs[result.store.files[f].blob];struct Cond{bool parent,active,taken,seen_else;};std::vector<Cond> conds;auto active=[&](){return conds.empty()||conds.back().active;};std::vector<Ref> pending;
        auto flush=[&](){if(pending.empty())return;bool needs=false;for(auto r:pending)if(result.kind(r)==Kind::identifier&&(unsupported_builtin(txt(r))||is(r,"__VA_ARGS__")||(macros.contains(txt(r))||is(r,"__cplusplus")))){needs=true;break;}if(needs){auto x=expanded(pending);for(auto r:x){if(result.output.count>=limits.output)fail(r,"output token budget exceeded");result.output.push(r);}}else for(auto r:pending){step(r);if(result.output.count>=limits.output)fail(r,"output token budget exceeded");result.output.push(r);}pending.clear();};
        for(std::size_t i=0;i<b.tokens.size();){auto begin=i;while(i<b.tokens.size()&&b.tokens[i].kind!=Kind::newline)++i;auto end=i;if(i<b.tokens.size())++i;if(begin==end)continue;Ref head{occ,narrow(begin),0};bool directive=(b.tokens[begin].flags&line_start)&&(is(head,"#")||is(head,"%:"));if(!directive){if(active())for(auto j=begin;j<end;++j)pending.push_back({occ,narrow(j),0});continue;}flush();if(begin+1==end)continue;Ref command{occ,narrow(begin+1),0};std::string cmd(txt(command));std::vector<Ref> a;for(auto j=begin+2;j<end;++j)a.push_back({occ,narrow(j),0});
            if(cmd=="if"||cmd=="ifdef"||cmd=="ifndef"){bool outer=active(),v=false;if(outer){if(cmd=="if")v=condition(a);else{if(a.size()!=1)fail(command,"expected one macro name");v=defined(a[0]);if(cmd=="ifndef")v=!v;}}conds.push_back({outer,outer&&v,outer&&v,false});result.events.push_back({command,5,static_cast<u32>(outer&&v)});}
            else if(cmd=="elif"||cmd=="else"||cmd=="endif"){if(conds.empty())fail(command,"unmatched conditional");auto& c=conds.back();if(cmd=="endif"){if(!a.empty())fail(command,"tokens after #endif");conds.pop_back();result.events.push_back({command,6,0});}else{if(c.seen_else)fail(command,"conditional after #else");if(cmd=="else"&&!a.empty())fail(command,"tokens after #else");bool v=c.parent&&!c.taken&&(cmd=="else"||condition(a));c.active=v;c.taken=c.taken||v;c.seen_else=cmd=="else";result.events.push_back({command,5,static_cast<u32>(v)});}}
            else if(active()){if(cmd=="define")define(a);else if(cmd=="undef"){if(a.size()!=1||result.kind(a[0])!=Kind::identifier)fail(command,"invalid #undef");auto old=macros.find(txt(a[0]));u32 id=old==macros.end()?0:old->second.id;if(old!=macros.end())macros.erase(old);result.events.push_back({a[0],2,id});}else if(cmd=="include"){auto dest=include_file(f,a,command);result.events.push_back({command,3,dest});file(dest,occ,command,depth+1);}else if(cmd=="pragma"&&a.size()==1&&is(a[0],"once")){once.insert(f);result.events.push_back({command,4,f});}else fail(command,"unsupported active directive: #"+cmd);}
        }flush();if(!conds.empty())throw Error(result.store.files[f].path+": unterminated conditional");
    }
public:Processor(const Store& s,bool compact,Limits l={},ContextPolicy p=ContextPolicy::strict):result(s,compact),limits(l),policy(p),owned_files(std::in_place,s){}
    Processor(const FileCatalogIndex& index,bool compact,Limits l={},ContextPolicy p=ContextPolicy::strict):result(index.store(),compact),limits(l),policy(p),shared_files(&index){}
    Processor(const FileCatalogIndex&&,bool,Limits={},ContextPolicy=ContextPolicy::strict)=delete;
    Result run(const std::vector<std::string>& roots){if(roots.empty())throw Error("empty ordered entry list");for(auto& name:roots){auto id=catalog().find(name);if(id==generated)throw Error("root not in catalog: "+name);file(id,generated,{generated,0,0},0);}return std::move(result);}
};
}
