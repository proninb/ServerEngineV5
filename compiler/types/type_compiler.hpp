#pragma once
// V5 01C: ordered declaration compiler for an explicitly bounded C++ data subset.
// No function execution, object binding, persisted schema or implicit host ABI.
#include "contextual_pp.hpp"
#include <deque>
#include <map>
#include <limits>
#include <charconv>
#include <sstream>
namespace v5::types {
using Id=std::uint32_t;
using Size=std::uint64_t;
using Text=std::vector<std::string>;
struct Error:std::runtime_error{using std::runtime_error::runtime_error;};
constexpr Size limit=0xffffffffULL;
inline Size add(Size a,Size b){if(a>limit||b>limit-a)throw Error("ABI size overflow");return a+b;}
inline Size mul(Size a,Size b){if(a&&b>limit/a)throw Error("ABI array size overflow");return a*b;}
inline Size align_up(Size a,Size b){if(!b||(b&(b-1)))throw Error("invalid alignment");return add(a,(b-(a&(b-1)))&(b-1));}
inline std::string join(const Text& t){std::string s;for(auto& x:t){if(!s.empty())s+=' ';s+=x;}return s;}
inline bool ident(std::string_view s){if(s.empty())return false;auto alpha=[](char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_';};if(!alpha(s[0]))return false;for(char c:s)if(!alpha(c)&&!(c>='0'&&c<='9'))return false;return true;}
struct TypeExpr{std::string name;std::vector<Text> args;unsigned pointers=0;bool ref=false,cnst=false;std::vector<Text> dims;};
struct Member{std::string name;TypeExpr type;Text init,attributes;std::string location;};
struct Param{std::string name;bool integer=false;};
struct Definition{std::string name,kind,location,scope;std::vector<Param> params;std::vector<TypeExpr> bases;std::vector<Member> members;std::vector<Text> callables;Text attributes,signature;Id primary_template=0;bool complete=false;};
struct ObjectDecl{std::string name;TypeExpr type;Text init;std::string location;Id resolved=0;bool static_storage=false;};
struct Slot{std::string name;Id type=0;Size offset=0,size=0,alignment=0;bool reference=false;};
struct Layout{Size size=0,alignment=1;Id shape=0;std::vector<Slot> bases,members;};
struct Nominal{std::string name;Id definition=0;Layout layout;bool complete=false,busy=false;std::string category="record";Id element=0;Size extent=0;std::vector<Id> type_arguments;std::vector<std::int64_t> int_arguments;};
enum class IdentityPolicy { cpp, v4 };
struct Env{std::string scope,injected;std::map<std::string,Id,std::less<>> types;std::map<std::string,std::int64_t,std::less<>> ints;};
// Signed int32 constant-expression subset: no silent overflow or unsupported ops.
class Integer {
    const Text& t;const Env& e;std::size_t p=0;
    std::int64_t check(std::int64_t x){if(x<INT32_MIN||x>INT32_MAX)throw Error("integer constant outside int32");return x;}
    bool take(std::string_view s){if(p<t.size()&&t[p]==s){++p;return true;}return false;}
    std::int64_t atom(){if(take("+"))return atom();if(take("-"))return check(-atom());if(take("(")){auto v=expr();if(!take(")"))throw Error("expected ) in constant expression");return v;}if(p==t.size())throw Error("missing integer constant");auto& s=t[p++];if(auto i=e.ints.find(s);i!=e.ints.end())return i->second;std::int64_t v=0;auto r=std::from_chars(s.data(),s.data()+s.size(),v);if(r.ec!=std::errc{}||r.ptr!=s.data()+s.size())throw Error("unsupported integer constant: "+s);return check(v);}
    std::int64_t term(){auto a=atom();for(;;){if(take("*"))a=check(a*atom());else if(take("/")){auto b=atom();if(!b)throw Error("division by zero");a=check(a/b);}else if(take("%")){auto b=atom();if(!b)throw Error("division by zero");a=check(a%b);}else return a;}}
    std::int64_t expr(){auto a=term();for(;;){if(take("+"))a=check(a+term());else if(take("-"))a=check(a-term());else return a;}}
public:Integer(const Text& t,const Env& e):t(t),e(e){} std::int64_t run(){auto x=expr();if(p!=t.size())throw Error("unsupported constant expression: "+join(t));return x;}
};
// Input views refer to the current PP Result. Only declaration records are owned.
struct Lexeme{std::string_view text;v5::pp::Ref origin;};
struct Cursor{
    std::vector<Lexeme> tokens;std::size_t p=0;const v5::pp::Result& source;
    explicit Cursor(const v5::pp::Result& r):source(r){tokens.reserve(static_cast<std::size_t>(r.output.count));r.output.visit([&](auto x){tokens.push_back({r.text(x),x});});}
    std::string_view peek(std::size_t n=0)const{return n<tokens.size()-p?tokens[p+n].text:std::string_view{};}
    bool end()const{return p==tokens.size();}
    std::string where()const{return tokens.empty()?"empty root":source.location(tokens[std::min(p,tokens.size()-1)].origin);}
    [[noreturn]] void fail(const std::string& s)const{throw Error(where()+": "+s+(end()?" at EOF":" near '"+std::string(peek())+"'"));}
    std::string pop(){if(end())fail("unexpected EOF");return std::string(tokens[p++].text);}
    bool take(std::string_view s){if(!end()&&peek()==s){++p;return true;}return false;}
    void need(std::string_view s){if(!take(s))fail("expected "+std::string(s));}
    std::string name(){if(!ident(peek()))fail("expected identifier");return pop();}
    Text slice(std::size_t a,std::size_t b)const{Text t;t.reserve(b-a);for(;a<b;++a)t.emplace_back(tokens[a].text);return t;}
    // Balanced capture of initializers and function bodies; does not validate expressions.
    Text until(std::initializer_list<std::string_view> stops){Text out;std::vector<std::string> closes;while(!end()){auto s=peek();if(closes.empty()&&std::find(stops.begin(),stops.end(),s)!=stops.end())return out;if(s=="("||s=="["||s=="{")closes.emplace_back(s=="("?")":s=="["?"]":"}");else if(s==")"||s=="]"||s=="}"){if(closes.empty()||closes.back()!=s)fail("unbalanced expression");closes.pop_back();}out.push_back(pop());}fail("unterminated expression");}
    Text balanced(std::string_view open,std::string_view close){need(open);auto t=until({close});need(close);return t;}
    Text attrs(){Text a;while(peek()=="["&&peek(1)=="["){p+=2;auto t=until({"]"});need("]");need("]");if(t.size()<3||t[0]!="cw"||t[1]!="::")fail("only cw metadata attributes admitted in 01C");a.push_back("[[");a.insert(a.end(),t.begin(),t.end());a.push_back("]]");}return a;}
    std::string qualified(){std::string n;if(take("::"))n="::";n+=name();while(take("::")){n+="::";n+=name();}return n;}
    TypeExpr type(){TypeExpr t;t.cnst=take("const");t.name=qualified();if(t.name=="unsigned"||t.name=="signed"){if(peek()=="char"||peek()=="short"||peek()=="int"||peek()=="long")t.name+=' '+pop();else t.name+=" int";}if(t.name=="long"||t.name=="signed long"||t.name=="unsigned long"){if(take("long"))t.name+=" long";if(peek()=="int")pop();}if(t.name=="short"||t.name=="signed short"||t.name=="unsigned short"){if(peek()=="int")pop();}
        if(take("<")){// Nested template arguments with separated closing brackets only.
            Text arg;int angle=0,paren=0;for(;;){if(end())fail("unterminated template arguments");auto s=peek();if(!paren&&!angle&&(s==","||s==">")){if(arg.empty())fail("empty template argument");t.args.push_back(std::move(arg));arg.clear();if(take(">"))break;need(",");continue;}if(s=="(")++paren;else if(s==")")--paren;else if(!paren&&s=="<")++angle;else if(!paren&&s==">")--angle;else if(s==">>"&&!paren){if(angle==0)fail("unsupported unparenthesized shift or extra template closer");pop();arg.push_back(">");--angle;if(!angle){t.args.push_back(std::move(arg));break;}arg.push_back(">");--angle;continue;}if(angle<0||paren<0)fail("unbalanced template argument");arg.push_back(pop());}}
        if(take("const"))t.cnst=true;
        indirection(t);return t;}
    void indirection(TypeExpr& t){while(take("*")){++t.pointers;if(take("const"))fail("qualified pointer declarator not supported");}t.ref=take("&");if(peek()=="&&")fail("rvalue reference not supported");}
    void dimensions(TypeExpr& t){while(take("[")){auto x=until({"]"});need("]");if(x.empty())fail("unsized array");t.dims.push_back(std::move(x));}}
};
class Compiler{
    std::map<std::string,Id,std::less<>> names,defs,aliases;
    std::set<std::string,std::less<>> namespaces;
    IdentityPolicy policy;
    static std::string qualify(const std::string& scope,const std::string& name){return scope.empty()?name:scope+"::"+name;}
    static std::string parent(std::string scope){auto p=scope.rfind("::");return p==std::string::npos?std::string{}:scope.substr(0,p);}
    bool declared(const std::string& n)const{return names.contains(n)||defs.contains(n)||aliases.contains(n)||namespaces.contains(n);}
    // Resolve first component lexically; qualified lookup never falls through
    // to an unrelated outer namespace after its first component is found.
    std::string lookup(std::string_view name,std::string scope)const{
        if(name.starts_with("::"))return std::string(name.substr(2));
        auto pos=name.find("::");auto first=std::string(name.substr(0,pos));
        for(;;){auto candidate=qualify(scope,first);if(declared(candidate))return candidate+(pos==std::string_view::npos?std::string{}:std::string(name.substr(pos)));if(scope.empty())break;scope=parent(scope);}
        return std::string(name);
    }
    std::map<std::string,Id,std::less<>> shapes;
    std::map<std::string,std::string,std::less<>> declaration_origins;
    std::vector<TypeExpr> alias_exprs{{}};
    std::vector<std::string> alias_names{{}};
    std::vector<Id> alias_ids{0};
    std::vector<bool> alias_using{false};
    std::vector<Definition> definitions{{}};
    std::deque<Nominal> nominals{{}};
    std::vector<ObjectDecl> objects;
    Id void_id=0;unsigned instantiate_depth=0;
    Id shape(Layout& l){std::ostringstream k;k<<l.size<<':'<<l.alignment<<':';for(auto& b:l.bases)k<<b.offset<<','<<b.size<<','<<b.alignment<<';';k<<'|';for(auto& m:l.members)k<<m.offset<<','<<m.size<<','<<m.alignment<<','<<m.reference<<';';auto [it,inserted]=shapes.emplace(k.str(),static_cast<Id>(shapes.size()+1));(void)inserted;return l.shape=it->second;}
    Id primitive(std::string n,Size s,Size a){Id id=v5::source::narrow(nominals.size());Nominal v;v.name=n;v.category="primitive";v.complete=true;v.layout.size=s;v.layout.alignment=a;shape(v.layout);nominals.push_back(std::move(v));names.emplace(std::move(n),id);return id;}
    void synonym(std::string n,std::string_view target){names.emplace(std::move(n),names.at(std::string(target)));}
    Id new_nominal(const std::string& n,Id def){auto id=v5::source::narrow(nominals.size());Nominal v;v.name=n;v.definition=def;nominals.push_back(std::move(v));names.emplace(n,id);return id;}
    struct Resolved{Id id;Size size,alignment;bool ref;};
    // Parse a type argument using the same grammar, without re-lexing a file.
    TypeExpr argument(const Text& a,const Env& e){(void)e;TypeExpr t;std::size_t p=0;if(p<a.size()&&a[p]=="const"){t.cnst=true;++p;}if(p<a.size()&&a[p]=="::"){t.name="::";++p;}if(p==a.size()||!ident(a[p]))throw Error("invalid type argument: "+join(a));t.name+=a[p++];while(p<a.size()&&a[p]=="::"){++p;if(p==a.size()||!ident(a[p]))throw Error("invalid qualified type argument");t.name+="::"+a[p++];}if(p<a.size()&&(t.name=="unsigned"||t.name=="signed"||t.name=="long")){if(a[p]=="int"||a[p]=="char"||a[p]=="short"||a[p]=="long")t.name+=' '+a[p++];}
        if(p<a.size()&&a[p]=="<"){++p;Text item;int depth=0;for(;;){if(p==a.size())throw Error("unterminated nested type argument");auto s=a[p++];if(!depth&&(s==","||s==">")){if(item.empty())throw Error("empty nested argument");t.args.push_back(std::move(item));item.clear();if(s==">")break;continue;}if(s=="<")++depth;if(s==">")--depth;item.push_back(s);}}
        while(p<a.size()&&a[p]=="*"){++t.pointers;++p;}if(p<a.size()&&a[p]=="&"){t.ref=true;++p;}if(p!=a.size())throw Error("unsupported type argument: "+join(a));return t;}
    Id decorated(const std::string& name,Id base,Size size,Size alignment,std::string category,Size extent=0){
        if(auto i=names.find(name);i!=names.end())return i->second;
        auto id=new_nominal(name,0);auto& n=nominals[id];n.layout.size=size;n.layout.alignment=alignment;n.complete=true;n.category=std::move(category);n.element=base;n.extent=extent;
        if(n.category=="const"){n.layout=nominals[base].layout;}else shape(n.layout);return id;
    }
    // Canonical template key is based on resolved nominal IDs/names and
    // evaluated integers, never on the spelling of aliases in the source.
    struct Binding{Id primary;std::string key;Env env;};
    Binding bind_template(const TypeExpr& t,const Env& e){
        auto key=lookup(t.name,e.scope);auto f=defs.find(key);if(f==defs.end())throw Error("unknown template: "+t.name);
        const auto& def=definitions[f->second];if(!def.complete||def.params.empty()||def.params.size()!=t.args.size())throw Error("template argument mismatch: "+t.name);
        Binding b{f->second,key+"<",{}};b.env.scope=def.scope;
        for(std::size_t i=0;i<t.args.size();++i){if(i)b.key+=",";auto& p=def.params[i];if(p.integer){auto v=Integer(t.args[i],e).run();b.env.ints.emplace(p.name,v);b.key+=std::to_string(v);}else{auto r=resolve(argument(t.args[i],e),e,false);b.env.types.emplace(p.name,r.id);b.key+=nominals[r.id].name;}}
        b.key+='>';return b;
    }
    void remember_arguments(Id id,const Binding& b){for(auto& p:definitions[b.primary].params){if(p.integer)nominals[id].int_arguments.push_back(b.env.ints.at(p.name));else nominals[id].type_arguments.push_back(b.env.types.at(p.name));}}
    Id base_id(const TypeExpr& t,const Env& e){if(auto i=e.types.find(t.name);i!=e.types.end()){if(t.args.empty())return i->second;if(e.injected!=t.name)throw Error("template parameter used as template");}auto key=lookup(t.name,e.scope);if(auto i=aliases.find(key);i!=aliases.end()){if(!t.args.empty())throw Error("alias templates unsupported");return alias_ids[i->second];}if(t.args.empty()){auto i=names.find(key);if(i==names.end())throw Error("unknown or dependent type: "+t.name);return i->second;}
        auto b=bind_template(t,e);if(auto i=names.find(b.key);i!=names.end())return i->second;
        if(instantiate_depth>=64)throw Error("template instantiation depth exceeded");
        auto id=new_nominal(b.key,b.primary);remember_arguments(id,b);++instantiate_depth;try{layout(id,b.env);}catch(...){--instantiate_depth;throw;}--instantiate_depth;return id;}
    Resolved resolve(const TypeExpr& t,const Env& e,bool need_complete=true){
        auto id=base_id(t,e);auto name=nominals[id].name;
        if(nominals[id].category=="reference"&&(t.cnst||t.pointers||t.ref||!t.dims.empty()))throw Error("reference alias declarator composition unsupported");
        if(t.cnst&&nominals[id].category!="const"){if(!nominals[id].complete||nominals[id].category=="array")throw Error("const incomplete/array alias unsupported");name="const<"+name+">";id=decorated(name,id,nominals[id].layout.size,nominals[id].layout.alignment,"const");}
        for(unsigned i=0;i<t.pointers;++i){name+="*";id=decorated(name,id,8,8,"pointer");}
        if(t.ref){if(id==void_id||(nominals[id].category=="const"&&nominals[id].element==void_id))throw Error("void reference");name+="&";id=decorated(name,id,8,8,"reference");}
        auto& n=nominals[id];if(!n.complete&&need_complete)throw Error("incomplete by-value type: "+name);Size size=n.layout.size,al=n.layout.alignment;
        if(!t.dims.empty()){if(n.category=="reference"||!n.complete||!size)throw Error("invalid array element type");for(auto it=t.dims.rbegin();it!=t.dims.rend();++it){auto count=Integer(*it,e).run();if(count<=0)throw Error("nonpositive array bound");size=mul(size,static_cast<Size>(count));name="array<"+name+","+std::to_string(count)+">";id=decorated(name,id,size,al,"array",static_cast<Size>(count));}}
        return {id,size,al,nominals[id].category=="reference"};
    }
    void layout(Id id,Env e){auto& n=nominals[id];if(n.complete)return;if(n.busy)throw Error("recursive by-value type: "+n.name);n.busy=true;auto& d=definitions[n.definition];e.scope=d.scope;
        // Inject the primary class name in a specialization's own definition.
        auto local=d.name.substr(d.scope.empty()?0:d.scope.size()+2);auto angle=local.find('<');if(angle!=std::string::npos)local.resize(angle);e.injected=local;e.types.try_emplace(local,id);
        Layout l;Size cursor=0;bool empty_base=false;std::set<Id> direct_bases;std::set<std::string> members;
        try{for(auto& b:d.bases){if(b.pointers||b.ref||b.cnst||!b.dims.empty())throw Error("invalid base declarator");auto r=resolve(b,e);auto& bn=nominals[r.id];if(!bn.definition||definitions[bn.definition].kind=="union"||!direct_bases.insert(r.id).second)throw Error("invalid or duplicate base");bool empty=bn.layout.members.empty()&&bn.layout.bases.empty();if(empty){if(d.bases.size()!=1)throw Error("multiple inheritance with empty base not supported");empty_base=true;}auto off=align_up(cursor,r.alignment);l.bases.push_back({bn.name,r.id,off,r.size,r.alignment,false});cursor=empty?cursor:add(off,r.size);l.alignment=std::max(l.alignment,r.alignment);}
            for(auto& m:d.members){if(!members.insert(m.name).second)throw Error("duplicate member "+m.name);auto r=resolve(m.type,e);if(!r.size)throw Error("void member "+m.name);if(d.kind=="union"&&r.ref)throw Error("union reference member");if(empty_base){auto leaf=r.id;while(nominals[leaf].category=="array"||nominals[leaf].category=="const")leaf=nominals[leaf].element;if(nominals[leaf].definition)throw Error("empty base with record-valued member not supported (EBO ambiguity)");}auto off=d.kind=="union"?0:align_up(cursor,r.alignment);l.members.push_back({m.name,r.id,off,r.size,r.alignment,r.ref});cursor=d.kind=="union"?std::max(cursor,r.size):add(off,r.size);l.alignment=std::max(l.alignment,r.alignment);}
            l.size=align_up(std::max<Size>(1,cursor),l.alignment);shape(l);n.layout=std::move(l);n.complete=true;n.busy=false;
        }catch(...){n.busy=false;throw;}}
    bool repeat(const std::string& key,const std::string& origin,const Text& signature){std::string s;for(auto& token:signature){s+=std::to_string(token.size());s+=':';s+=token;}auto [i,inserted]=declaration_origins.emplace(key,origin+"\n"+s);if(inserted)return false;if(i->second!=origin+"\n"+s)throw Error(origin+": conflicting declaration of "+key);return true;}
    void alias(std::string n,TypeExpr t,std::string loc,const Text& sig,const std::string& scope,bool is_using){
        Env e;e.scope=scope;auto r=resolve(t,e,false);auto target=r.id;
        if(policy==IdentityPolicy::v4){const auto& base=nominals[target];bool scalar=base.category=="primitive"&&target!=void_id;bool named=base.category=="scalar_alias";bool derived=base.category=="pointer"||base.category=="array";
            if((!is_using&&!scalar)||(is_using&&!scalar&&!named&&!derived))throw Error(loc+": alias outside V4 supported scalar/pointer/array contract");
            if(auto i=aliases.find(n);i!=aliases.end()){
                auto old=alias_ids[i->second];auto intrinsic=[&](Id x){while(nominals[x].category=="scalar_alias")x=nominals[x].element;return x;};
                if(is_using&&alias_using[i->second]&&intrinsic(old)==intrinsic(target))return;
                if(repeat("alias:"+n,loc,sig))return;
                throw Error(loc+": conflicting alias "+n);
            }
            if(declared(n))throw Error(loc+": duplicate type name "+n);
            if(is_using&&(scalar||named)){auto underlying=target;while(nominals[underlying].category=="scalar_alias")underlying=nominals[underlying].element;target=decorated(n,underlying,base.layout.size,base.layout.alignment,"scalar_alias");}
        }else{if(repeat("alias:"+n,loc,sig))return;if(declared(n))throw Error(loc+": duplicate type name "+n);}
        if(policy==IdentityPolicy::v4)repeat("alias:"+n,loc,sig);
        auto id=v5::source::narrow(alias_exprs.size());alias_exprs.push_back(std::move(t));alias_names.push_back(n);alias_ids.push_back(target);alias_using.push_back(is_using);aliases.emplace(std::move(n),id);
    }
    void record(Cursor& c,std::vector<Param> params,bool explicit_specialization,std::size_t start,std::string loc,const std::string& scope){Definition d;d.scope=scope;d.location=loc;d.kind=c.pop();d.attributes=c.attrs();Binding binding{};if(explicit_specialization){auto t=c.type();if(t.args.empty()||t.pointers||t.ref||t.cnst)c.fail("explicit specialization requires a concrete template-id");Env e;e.scope=scope;binding=bind_template(t,e);d.name=t.name;d.primary_template=binding.primary;if(d.kind=="union"||definitions[binding.primary].kind=="union"){if(d.kind!=definitions[binding.primary].kind)c.fail("specialization tag mismatch");}}else{d.name=c.name();if(c.peek()=="<")c.fail("partial specialization unsupported");}auto local_name=d.name;auto after=c.attrs();d.attributes.insert(d.attributes.end(),after.begin(),after.end());d.params=std::move(params);d.name=explicit_specialization?binding.key:qualify(scope,d.name);
        if(c.take(";")){if(explicit_specialization)c.fail("specialization forward declaration unsupported");if(!d.params.empty())c.fail("template forward declaration not supported");if(auto i=defs.find(d.name);i!=defs.end()){if(definitions[i->second].kind!=d.kind)c.fail("conflicting record tag");return;}if(declared(d.name))c.fail("duplicate type name");auto def=v5::source::narrow(definitions.size());definitions.push_back(d);defs.emplace(d.name,def);new_nominal(d.name,def);return;}
        if(c.take(":")){if(d.kind=="union")c.fail("union base");do{if(c.peek()=="public"||c.peek()=="protected"||c.peek()=="private")c.pop();if(c.peek()=="virtual")c.fail("virtual inheritance unsupported");d.bases.push_back(c.type());}while(c.take(","));}c.need("{");
        while(!c.take("}")){if(c.end())c.fail("unterminated record");if(c.take(";"))continue;if((c.peek()=="public"||c.peek()=="private"||c.peek()=="protected")&&c.peek(1)==":"){c.p+=2;continue;}auto begin=c.p;auto location=c.where();auto attrs=c.attrs();if(c.peek()=="virtual"||c.peek()=="static"||c.peek()=="mutable"||c.peek()=="friend"||c.peek()=="using"||c.peek()=="typedef"||c.peek()=="struct"||c.peek()=="class"||c.peek()=="union"||c.peek()=="template"||c.peek()=="alignas")c.fail("unsupported member declaration");
            bool ctor=c.peek()==local_name&&c.peek(1)=="(";if(ctor){c.pop();}else{auto t=c.type();auto n=c.name();if(n=="operator"&&policy==IdentityPolicy::v4){
                if(c.take("[")){c.need("]");n+="[]";}else if(c.take("(")){c.need(")");n+="()";}else if(c.peek()=="="||c.peek()=="!"||c.peek()=="+="||c.peek()=="-="||c.peek()=="=="||c.peek()=="!="||c.peek()=="<"||c.peek()==">"||c.peek()=="<="||c.peek()==">=")n+=c.pop();else c.fail("unsupported operator declaration");
                if(c.peek()!="(")c.fail("expected operator parameters");
            }if(c.peek()!="("){
                auto spec=t;spec.pointers=0;spec.ref=false;
                for(;;){c.dimensions(t);Text init;if(c.take("="))init=c.until({";",","});else if(c.peek()=="{"){init=c.balanced("{","}");init.insert(init.begin(),"{");init.push_back("}");}if(std::any_of(d.params.begin(),d.params.end(),[&](const Param& param){return param.name==n;}))c.fail("member shadows template parameter");d.members.push_back({std::move(n),std::move(t),std::move(init),attrs,location});if(!c.take(",")){c.need(";");break;}location=c.where();t=spec;c.indirection(t);n=c.name();if(c.peek()=="(")c.fail("mixed callable and data declarators unsupported");}continue;}}

            // Ordinary callable syntax is captured, never executed. Constructor
            // initializer lists and operators require a later semantic stage.
            c.balanced("(",")");while(c.peek()=="const"||c.peek()=="noexcept"){auto q=c.pop();if(q=="noexcept"&&c.peek()=="(")c.balanced("(",")");}if(c.peek()==":"){
                if(!ctor||policy!=IdentityPolicy::v4)c.fail("constructor initializer list deferred to 01D");
                c.need(":");do{(void)c.qualified();if(c.peek()=="(")c.balanced("(",")");else if(c.peek()=="{")c.balanced("{","}");else c.fail("expected constructor member initializer");}while(c.take(","));if(c.peek()!="{")c.fail("expected constructor body");
            }if(c.peek()=="{"){c.balanced("{","}");c.take(";");}else if(c.take("=")){if(c.peek()!="default"&&c.peek()!="delete")c.fail("unsupported callable = clause");c.pop();c.need(";");}else c.need(";");d.callables.push_back(c.slice(begin,c.p));}
        c.need(";");d.complete=true;d.signature=c.slice(start,c.p);
        if(explicit_specialization){d.name=binding.key;if(repeat("record:"+d.name,loc,d.signature))return;
            if(names.contains(d.name))c.fail("specialization after instantiation or conflicting specialization");
            auto def=v5::source::narrow(definitions.size());auto id=new_nominal(d.name,def);definitions.push_back(std::move(d));remember_arguments(id,binding);layout(id,{});return;}
        if(repeat("record:"+d.name,loc,d.signature))return;
        Id def=0,id=0;if(auto f=defs.find(d.name);f!=defs.end()){def=f->second;if(definitions[def].complete||definitions[def].kind!=d.kind||!d.params.empty())c.fail("conflicting record definition");id=names.at(d.name);definitions[def]=std::move(d);}else{if(declared(d.name))c.fail("duplicate record name");def=v5::source::narrow(definitions.size());defs.emplace(d.name,def);if(d.params.empty())id=new_nominal(d.name,def);definitions.push_back(std::move(d));}if(id)layout(id,{});}
public:
    explicit Compiler(IdentityPolicy policy=IdentityPolicy::cpp):policy(policy){void_id=primitive("void",0,1);primitive("bool",1,1);primitive("char",1,1);primitive("signed char",1,1);primitive("unsigned char",1,1);primitive("short",2,2);primitive("unsigned short",2,2);primitive("int",4,4);primitive("unsigned int",4,4);primitive("long",4,4);primitive("unsigned long",4,4);primitive("long long",8,8);primitive("unsigned long long",8,8);primitive("float",4,4);primitive("double",8,8);for(auto [a,b]:std::initializer_list<std::pair<const char*,const char*>>{{"signed int","int"},{"signed short","short"},{"signed long","long"},{"signed long long","long long"},{"int8_t","signed char"},{"uint8_t","unsigned char"},{"int16_t","short"},{"uint16_t","unsigned short"},{"int32_t","int"},{"uint32_t","unsigned int"},{"int64_t","long long"},{"uint64_t","unsigned long long"}})synonym(a,b);}
private:
    void parse_scope(Cursor& c,const std::string& scope,unsigned depth){if(depth>256)c.fail("namespace nesting limit exceeded");while(!c.end()){if(c.take(";"))continue;if(depth&&c.take("}"))return;auto start=c.p;auto loc=c.where();try{
            if(c.take("namespace")){auto n=qualify(scope,c.name());if(declared(n)&&!namespaces.contains(n))c.fail("namespace conflicts with declaration");namespaces.insert(n);c.need("{");parse_scope(c,n,depth+1);continue;}std::vector<Param> params;bool explicit_specialization=false;if(c.take("template")){c.need("<");if(c.take(">"))explicit_specialization=true;else{std::set<std::string> seen;do{bool integer=c.take("int");if(!integer&&!c.take("typename")&&!c.take("class"))c.fail("only type and int template parameters supported");auto name=c.name();if(!seen.insert(name).second)c.fail("duplicate template parameter");params.push_back({name,integer});}while(c.take(","));c.need(">");}}
            if(c.peek()=="struct"||c.peek()=="class"||c.peek()=="union"){record(c,std::move(params),explicit_specialization,start,loc,scope);continue;}if(explicit_specialization||!params.empty())c.fail("only class templates supported");if(c.take("using")){auto name=c.name();c.need("=");auto t=c.type();c.dimensions(t);c.need(";");alias(qualify(scope,name),std::move(t),loc,c.slice(start,c.p),scope,true);continue;}if(c.take("typedef")){auto t=c.type();auto name=c.name();c.dimensions(t);c.need(";");alias(qualify(scope,name),std::move(t),loc,c.slice(start,c.p),scope,false);continue;}
            bool static_storage=c.take("static");auto t=c.type();auto name=c.name();c.dimensions(t);Text init;if(c.take("="))init=c.until({";",","});else if(c.peek()=="{"){init=c.balanced("{","}");init.insert(init.begin(),"{");init.push_back("}");}c.need(";");Env e;e.scope=scope;auto v=resolve(t,e);if(!v.size)throw Error("void object");name=qualify(scope,name);if(!repeat("object:"+name,loc,c.slice(start,c.p)))objects.push_back({name,std::move(t),std::move(init),loc,v.id,static_storage});
        }catch(const Error& e){throw Error(loc+": "+e.what());}}if(depth)c.fail("unterminated namespace");}
public:
    void consume(const v5::pp::Result& r){Cursor c(r);parse_scope(c,"",0);}
    const auto& scope_names()const{return namespaces;}
    const Layout& get(std::string_view name)const{if(name.starts_with("::"))name.remove_prefix(2);auto i=names.find(name);Id id=0;if(i!=names.end())id=i->second;else if(auto a=aliases.find(name);a!=aliases.end())id=alias_ids[a->second];else throw Error("unknown type: "+std::string(name));if(!nominals[id].complete)throw Error("incomplete type");return nominals[id].layout;}
    Id identity(std::string_view name)const{if(name.starts_with("::"))name.remove_prefix(2);return names.at(std::string(name));}
    const auto& records()const{return definitions;}const auto& types()const{return nominals;}const auto& globals()const{return objects;}const auto& alias_table()const{return aliases;}Id alias_target(Id id)const{return alias_ids.at(id);}
    std::size_t shape_count()const{return shapes.size();}
    std::uint64_t digest()const{v5::source::Digest d;d.word(static_cast<unsigned>(policy));for(auto& ns:namespaces)d.text(ns);for(auto& x:definitions){d.text(x.name);d.text(x.kind);d.text(x.location);d.word(x.primary_template);for(auto& t:x.signature)d.text(t);}for(auto& n:nominals){d.text(n.name);d.word(n.definition);d.text(n.category);d.word(n.element);d.word(n.extent);for(auto x:n.type_arguments)d.word(x);for(auto x:n.int_arguments)d.word(static_cast<std::uint64_t>(x));d.word(n.complete);d.word(n.layout.size);d.word(n.layout.alignment);d.word(n.layout.shape);for(auto& s:n.layout.bases){d.word(s.type);d.word(s.offset);}for(auto& s:n.layout.members){d.text(s.name);d.word(s.type);d.word(s.offset);d.word(s.size);}}for(auto& [name,i]:aliases){d.text(name);d.word(alias_ids[i]);}for(auto& o:objects){d.text(o.name);d.text(o.location);d.word(o.resolved);d.word(o.static_storage);for(auto& t:o.init)d.text(t);}return d.value;}
};
}
