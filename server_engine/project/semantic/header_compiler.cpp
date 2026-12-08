#include "header_compiler.hpp"
#include "../../diagnostics/compiler_diagnostics.hpp"
#include <algorithm>
#include <bit>
#include <charconv>
#include <limits>
#include <string>
#include <utility>
namespace cw::server {
namespace {
using K=token_kind; using I=semantic_intrinsic; using D=semantic_derived_kind;
using R=semantic_record_kind; using A=semantic_access; using V=semantic_value_kind;
using F=compiler_failure_kind; using T=semantic_type_ref;
constexpr auto invalid=server_status::project_configuration_invalid;
struct rejected {header_location location;F kind;std::string_view detail;};
struct status_failure {server_status status;};
struct resolved_type {T type;bool complete=true,named=false,indirect=false,is_reference=false;};
struct operand {semantic_value value;identity_ref enum_owner;string_id reference;header_location reference_at,location;bool explicit_value=false,member_initializer=false,body_assignment=false;};
struct named_step {string_id name{};std::uint64_t index=0;};
struct nested_operand {string_id root;std::vector<named_step> path;operand op;};
struct resolved_override {std::vector<semantic_step> steps;semantic_value value;};
struct number {bool valid=false,real=false;std::uint64_t bits=0;};
// V4 prepared_include_v2.cpp::parse_prepared_number_v2: Header f/F rounds
// to float BEFORE promotion to canonical double; Source has a different rule.
number decode_number(std::string_view s) noexcept {
    if(s.empty())return {};
    if(s.find_first_of(".eE")!=std::string_view::npos){
        const bool single=s.back()=='f'||s.back()=='F';double n=0;
        if(single){s.remove_suffix(1);float f=0;const auto p=std::from_chars(s.data(),s.data()+s.size(),f);if(p.ec!=std::errc{}||p.ptr!=s.data()+s.size())return {};n=f;}
        else {const auto p=std::from_chars(s.data(),s.data()+s.size(),n);if(p.ec!=std::errc{}||p.ptr!=s.data()+s.size())return {};}
        return {true,true,std::bit_cast<std::uint64_t>(n)};
    }
    std::uint64_t n=0;const auto p=std::from_chars(s.data(),s.data()+s.size(),n,10);
    return {p.ec==std::errc{}&&p.ptr==s.data()+s.size(),false,n};
}
bool reference(D k) noexcept{return k==D::lvalue_reference||k==D::rvalue_reference;}
bool cv(D k) noexcept{return k==D::const_qualified||k==D::volatile_qualified;}
bool integer(semantic_value v) noexcept{return v.kind==V::signed_integer||v.kind==V::unsigned_integer;}
bool integral(I i) noexcept{return i>=I::bool_type&&i<=I::unsigned_long_long;}
identity_ref type_who(T t) noexcept{return t.kind()==semantic_type_kind::named?identity_ref::from_raw(0x80000000u|t.payload()):identity_ref{};}
// Direct port of scalar_type_names.hpp, not a separate type catalog.
I scalar_name(std::string_view n,bool standard=false) noexcept {
    struct entry {std::string_view name;I type;};
    constexpr entry fixed[]={{"int8_t",I::signed_char},{"uint8_t",I::unsigned_char},{"int16_t",I::signed_short},{"uint16_t",I::unsigned_short},{"int32_t",I::signed_int},{"uint32_t",I::unsigned_int},{"int64_t",I::signed_long_long},{"uint64_t",I::unsigned_long_long},{"intmax_t",I::signed_long_long},{"uintmax_t",I::unsigned_long_long}};
    constexpr entry short_names[]={{"byte",I::unsigned_char},{"sbyte",I::signed_char},{"uchar",I::unsigned_char},{"ushort",I::unsigned_short},{"uint",I::unsigned_int},{"ulong",I::unsigned_long},{"longlong",I::signed_long_long},{"ulonglong",I::unsigned_long_long},{"int8",I::signed_char},{"uint8",I::unsigned_char},{"int16",I::signed_short},{"uint16",I::unsigned_short},{"int32",I::signed_int},{"uint32",I::unsigned_int},{"int64",I::signed_long_long},{"uint64",I::unsigned_long_long},{"i8",I::signed_char},{"u8",I::unsigned_char},{"i16",I::signed_short},{"u16",I::unsigned_short},{"i32",I::signed_int},{"u32",I::unsigned_int},{"i64",I::signed_long_long},{"u64",I::unsigned_long_long}};
    for(const auto& e:fixed)if(e.name==n)return e.type;
    if(!standard)for(const auto& e:short_names)if(e.name==n)return e.type;
    return I::none;
}
bool enum_fits(I t,semantic_value value) noexcept {
    bool sign=false;unsigned bits=0;
    switch(t){case I::bool_type:return value.bits()<=1;
    case I::char_type:case I::signed_char:sign=true;bits=8;break;
    case I::unsigned_char:case I::char8_type:bits=8;break;
    case I::signed_short:sign=true;bits=16;break;
    case I::unsigned_short:case I::char16_type:bits=16;break;
    case I::signed_int:sign=true;bits=32;break;
    case I::unsigned_int:case I::char32_type:bits=32;break;
    case I::signed_long:case I::signed_long_long:case I::wchar_type:sign=true;bits=64;break;
    case I::unsigned_long:case I::unsigned_long_long:bits=64;break;
    default:return false;}
    if(value.kind==V::signed_integer&&(value.bits()>>63))return sign&&(bits==64||value.bits()>=(std::uint64_t{0}-(std::uint64_t{1}<<(bits-1))));
    return bits==64&&!sign?true:value.bits()<=((std::uint64_t{1}<<(bits-(sign?1u:0u)))-1);
}
// Scoped production migration of scalar compatibility from construction_semantics.hpp.
// String backing and nested aggregate operands are not accepted by this parser yet.
bool compatible(const prepared_types& types,T t,semantic_value value) noexcept {
    while(const auto* d=types.derived(t)){
        if(cv(d->kind)){t=d->child;continue;}
        if(reference(d->kind))return value.kind==V::zero||value.kind==V::member_binding||value.kind==V::object_binding;
        if(d->kind==D::pointer)return value.kind==V::zero||(integer(value)&&value.bits()==0);
        if(d->kind==D::bounded_array)return value.kind==V::zero;
        return false;
    }
    I i=I::none;
    if(t.kind()==semantic_type_kind::named){const auto* n=types.find(type_who(t));if(!n)return false;
        if(n->kind==semantic_named_kind::enumeration)return value.kind==V::zero||integer(value);
        if(n->kind!=semantic_named_kind::nominal_scalar)return value.kind==V::zero;
        i=n->storage;
    }else if(t.kind()==semantic_type_kind::intrinsic)i=static_cast<I>(t.payload());
    if(i==I::nullptr_type)return value.kind==V::zero||(integer(value)&&!value.bits());
    if(i>=I::float_type&&i<=I::long_double_type)return value.kind==V::zero||integer(value)||value.kind==V::real;
    return integral(i)&&(value.kind==V::zero||integer(value));
}
class parser final {
public:
    explicit parser(header_compilation& m):model(m),types(m.types),ids(m.identities),strings(m.strings){}
    void root(semantic_token_input& stream,file_id file){input=&stream;root_file=file;token={};last={file,{}};static_scope_name={};advance();scope(ids.root(),false,0);}
private:
    header_compilation& model;prepared_types& types;identity_space& ids;string_table& strings;
    semantic_token_input* input=nullptr;canonical_token token{};file_id root_file{};header_location last{};string_id static_scope_name{};
    struct replay_frame {
        const header_template_definition* definition=nullptr;
        string_id template_name{},specialization{};
        std::vector<std::pair<string_id,resolved_type>> bindings;
        std::vector<std::int64_t> integers;
        std::size_t next=0;
        header_template_token pending{};
        bool has_pending=false;
        // Borrow the immutable definition. Transform just the emitted token;
        // a negative integer substitution emits '-' then its magnitude.
        bool read(header_template_token& t) noexcept {
            if(has_pending){t=pending;has_pending=false;return true;}
            if(next==definition->tokens.size())return false;
            const auto i=next++;t=definition->tokens[i];
            if(i==1||(t.kind==K::identifier&&t.identifier==template_name&&
                (next==definition->tokens.size()||definition->tokens[next].kind!=K::less)))t.identifier=specialization;
            if(t.kind!=K::identifier)return true;
            for(std::size_t j=0;j<definition->parameters.size();++j){
                const auto& p=definition->parameters[j];
                if(p.type||p.name!=t.identifier)continue;
                const auto n=integers[j];t.kind=K::pp_number;t.identifier={};t.numeric=1;
                t.bits=n<0?std::uint64_t{0}-static_cast<std::uint64_t>(n):static_cast<std::uint64_t>(n);
                if(n<0){pending=t;has_pending=true;t.kind=K::minus;t.numeric=0;t.bits=0;}
                break;
            }
            return true;
        }
    };
    replay_frame* replay=nullptr;
    number replay_number{};
    unsigned template_depth=0;
    // V4 remembers the class/union family of WHO-only forward declarations.
    std::vector<std::uint8_t> record_families;
    header_location loc()const noexcept{return token.source.file?header_location{token.source.file,{token.source.physical.offset,token.source.physical.length}}:last;}
    [[noreturn]] void fail(std::string_view detail,F kind=F::semantic)const{throw rejected{loc(),kind,detail};}
    [[noreturn]] static void fail_at(header_location l,std::string_view d,F k=F::semantic){throw rejected{l,k,d};}
    void require(server_status s,std::string_view d){if(succeeded(s))return;if(s==server_status::io_error)throw status_failure{s};fail(d);}
    void advance(){if(token.source.file)last={token.source.file,{token.source.physical.offset+token.source.physical.length,0}};if(replay){token={};replay_number={};header_template_token t;if(replay->read(t)){token.source.file=t.location.file;token.source.physical.kind=t.kind;token.source.physical.offset=t.location.range.offset;token.source.physical.length=t.location.range.length;token.identifier=t.identifier;replay_number={t.numeric!=0,t.numeric==2,t.bits};}return;}const auto s=input->next(token);if(!succeeded(s))throw status_failure{s};}
    K kind()const noexcept{return token.source.physical.kind;}
    bool at(K k)const noexcept{return kind()==k;}
    bool take(K k){if(!at(k))return false;advance();return true;}
    void expect(K k,std::string_view d){if(!take(k))fail(d,F::syntax);}
    string_id identifier(std::string_view d)const {if(!at(K::identifier)||!token.identifier)fail(d,F::syntax);return token.identifier;}
    number current_number()const noexcept{return at(K::pp_number)?(replay?replay_number:decode_number(token.source.spelling)):number{};}
    header_template_token capture()const noexcept{const auto n=current_number();return {n.bits,loc(),token.identifier,kind(),static_cast<std::uint8_t>(n.valid?(n.real?2:1):0)};}
    void template_close(){if(at(K::shift_right)){token.source.physical.kind=K::greater;return;}expect(K::greater,"Expected '>' after template arguments");}
    resolved_type named_type(identity_ref id){resolved_type out;if(auto alias=model.alias(id))out.type=alias;else if(const auto* t=types.find(id);t&&t->kind==semantic_named_kind::intrinsic_alias)out.type=types.intrinsic(t->storage);else{out.named=true;const auto* entry=types.find(id);out.complete=entry&&entry->defined;out.type=types.named(id);}return out;}
    bool template_name(identity_ref id)const{return model.templates.contains(id.value());}
    bool type_key(T t,std::string& key,unsigned depth=0){
        if(depth>128||key.size()>65536)return false;
        if(t.kind()==semantic_type_kind::intrinsic){static constexpr std::string_view names[]={"?","void","bool","char","signed char","unsigned char","wchar_t","char8_t","char16_t","char32_t","short","unsigned short","int","unsigned int","long","unsigned long","long long","unsigned long long","float","double","long double","nullptr_t"};if(t.payload()>=std::size(names))return false;key+=names[t.payload()];return true;}
        if(const auto* d=types.derived(t)){static constexpr std::string_view names[]={"const(","volatile(","ptr(","lref(","rref(","array(","unsized("};const auto copy=*d;key+=names[static_cast<unsigned>(copy.kind)];if(!type_key(copy.child,key,depth+1))return false;if(copy.kind==D::bounded_array){key+=',';key+=std::to_string(copy.extent);}key+=')';return true;}
        auto id=type_who(t);if(!types.find(id))return false;std::vector<string_id> parts;while(id&&id!=ids.root()){identity_record r;if(!ids.record(id,r))return false;parts.push_back(r.name);id=r.parent;}for(auto it=parts.rbegin();it!=parts.rend();++it){key+="::";key+=strings.get(*it);}return true;
    }
    resolved_type instantiate(identity_ref& id,identity_ref argument_scope,bool resolve_only=false){
        const auto found=model.templates.find(id.value());if(found==model.templates.end())fail("Type is not a visible template");const auto* def=&found->second;
        const bool alias=def->tokens.front().kind==K::kw_using;if(alias&&resolve_only)fail("Alias templates do not have explicit specializations",F::unsupported);
        if(template_depth>=64)fail("Template instantiation depth exceeded",F::unsupported);++template_depth;struct depth_guard{unsigned& depth;~depth_guard(){--depth;}} guard{template_depth};
        const auto template_id=def->tokens[1].identifier;std::string key(strings.get(template_id));key+='<';replay_frame frame;std::vector<std::int64_t> integers;
        advance();for(std::size_t i=0;i<def->parameters.size();++i){const auto& p=def->parameters[i];if(i){expect(K::comma,"Expected ',' between template arguments");key+=',';}if(p.type){auto t=parse_type(argument_scope);frame.bindings.emplace_back(p.name,t);if(!type_key(t.type,key))fail("Invalid template type argument");integers.push_back(0);}else{const auto n=expression();if(n<(std::numeric_limits<int>::min)()||n>(std::numeric_limits<int>::max)())fail("Template int argument is out of range");integers.push_back(n);key+=std::to_string(n);}if(key.size()>65536)fail("Template specialization name limit exceeded",F::unsupported);}
        template_close();key+='>';string_id name;require(strings.intern(key,name),"Template specialization name");id=resolve(def->scope,name,identity_kind::type,"Template specialization identity");if(resolve_only)return {};
        ++model.template_requests;if(types.find(id)||model.alias(id)){++model.template_hits;return named_type(id);}
        if(const auto e=model.specializations.find(id.value());e!=model.specializations.end()){def=&e->second;frame.bindings.clear();integers.clear();}
        frame.definition=def;frame.template_name=template_id;frame.specialization=name;frame.integers=std::move(integers);
        // Same parser, local replay cursor. Restore the argument stream including
        // a pending second '>' of a shift_right token, even on failure.
        struct restore{parser& p;replay_frame* old;canonical_token tok;header_location last;number numeric;~restore(){p.replay=old;p.token=tok;p.last=last;p.replay_number=numeric;}} saved{*this,replay,token,last,replay_number};
        replay=&frame;token={};advance();++model.template_replays;if(alias)using_decl(def->scope);else record(def->scope,0);if(!at(K::invalid))fail("Unexpected tokens after instantiated record",F::syntax);return named_type(id);
    }
    void template_decl(identity_ref owner){
        header_template_definition def;def.scope=owner;def.root=root_file;advance();expect(K::less,"Expected '<' after template");while(!at(K::greater)){header_template_parameter p;p.type=at(K::kw_typename)||at(K::kw_class);if(!p.type&&!at(K::kw_int))fail("Template parameters support typename/class and int",F::unsupported);advance();p.name=identifier("Expected template parameter name");if(std::any_of(def.parameters.begin(),def.parameters.end(),[&](auto x){return x.name==p.name;}))fail("Duplicate template parameter");if(def.parameters.size()>=32)fail("Template parameter limit exceeded",F::unsupported);def.parameters.push_back(p);advance();if(at(K::greater))break;expect(K::comma,"Expected ',' between template parameters");if(at(K::greater))fail("Trailing comma in template parameters",F::syntax);}
        const bool explicit_spec=def.parameters.empty();advance();const bool alias=at(K::kw_using);if((!alias&&!at(K::kw_struct)&&!at(K::kw_class))||(alias&&explicit_spec))fail("Expected a record or alias template",F::unsupported);
        auto save=[&]{if(def.tokens.size()>=1000000)fail("Template token limit exceeded",F::unsupported);if(at(K::string_literal)||at(K::raw_string_literal)||at(K::character_literal))fail("V5 Header template literal grammar is not migrated",F::unsupported);def.tokens.push_back(capture());advance();};
        save();if(at(K::l_bracket))fail("V5 Header record attributes are not migrated",F::unsupported);const auto name=identifier("Expected template record name");if(std::any_of(def.parameters.begin(),def.parameters.end(),[&](auto p){return p.name==name;}))fail("Template record shadows its parameter");def.who=resolve(owner,name,identity_kind::type,"Template identity");if(types.find(def.who)||model.alias(def.who))fail("Template conflicts with a concrete type or alias");save();
        if(alias){while(!at(K::invalid)&&!at(K::semicolon))save();}else{if(explicit_spec){if(!at(K::less))fail("Expected arguments for explicit specialization",F::syntax);(void)instantiate(def.who,owner,true);}if(at(K::colon)){do{if(at(K::invalid)||at(K::semicolon))fail("Incomplete template base list",F::syntax);save();}while(!at(K::l_brace));}if(!at(K::l_brace))fail("Template requires a record body",F::unsupported);std::size_t braces=0;do{if(at(K::invalid))fail("Unterminated template record",F::syntax);if(at(K::kw_template))fail("Nested template declarations are unsupported",F::unsupported);if(at(K::l_brace))++braces;else if(at(K::r_brace))--braces;save();}while(braces);}
        if(!at(K::semicolon))fail("Expected ';' after template declaration",F::syntax);def.tokens.push_back(capture());auto& registry=explicit_spec?model.specializations:model.templates;
        if(const auto it=registry.find(def.who.value());it!=registry.end()){const auto& prev=it->second;if(prev.root==def.root)fail("Duplicate template definition in one Header root");bool same=prev.parameters.size()==def.parameters.size()&&prev.tokens.size()==def.tokens.size();for(std::size_t i=0;same&&i<prev.parameters.size();++i)same=prev.parameters[i].name==def.parameters[i].name&&prev.parameters[i].type==def.parameters[i].type;for(std::size_t i=0;same&&i<prev.tokens.size();++i){const auto& a=prev.tokens[i];const auto& b=def.tokens[i];same=a.kind==b.kind&&a.identifier==b.identifier&&a.numeric==b.numeric&&a.bits==b.bits;}if(!same)fail("Conflicting template definitions across Header roots");advance();return;}
        if(explicit_spec&&types.find(def.who))fail("Explicit specialization follows instantiation");registry.emplace(def.who.value(),std::move(def));advance();
    }
    identity_ref visible(identity_ref from,string_id name,identity_kind k)const noexcept{for(auto current=from;current;){if(auto x=ids.find(current,name,k))return x;if(current==ids.root())break;identity_record r;if(!ids.record(current,r))break;current=r.parent;}return {};}
    identity_ref resolve(identity_ref parent,string_id name,identity_kind k,std::string_view detail){identity_ref x;require(ids.resolve(parent,name,k,x),detail);return x;}
    void contribution(identity_ref id,header_location l,header_contribution_kind k){model.contributions.push_back({id,root_file,l,k});}
    static bool access_start(K k)noexcept{return k==K::kw_public||k==K::kw_protected||k==K::kw_private;}
    A access(){const A a=at(K::kw_public)?A::public_access:at(K::kw_protected)?A::protected_access:A::private_access;advance();return a;}
    static A default_access(R r)noexcept{return r==R::class_type?A::private_access:A::public_access;}
    static bool builtin(K k) noexcept {switch(k){case K::kw_void:case K::kw_bool:case K::kw_char:case K::kw_wchar_t:case K::kw_char8_t:case K::kw_char16_t:case K::kw_char32_t:case K::kw_short:case K::kw_int:case K::kw_long:case K::kw_signed:case K::kw_unsigned:case K::kw_float:case K::kw_double:return true;default:return false;}}
    // Grammar and error messages: V4 header_parser_v2.cpp::parse_intrinsic.
    I intrinsic(){bool sign=false,unsign=false,short_type=false;unsigned longs=0;
        while(at(K::kw_signed)||at(K::kw_unsigned)||at(K::kw_short)||at(K::kw_long)){
            if(at(K::kw_signed)||at(K::kw_unsigned)){if(sign||unsign)fail("Invalid signed/unsigned type specifier combination",F::syntax);sign=at(K::kw_signed);unsign=!sign;}
            else if(at(K::kw_short)){if(short_type||longs)fail("Invalid short/long type specifier combination",F::syntax);short_type=true;}
            else {if(short_type||longs==2)fail("Invalid long type specifier combination",F::syntax);++longs;}advance();
        }
        if(at(K::identifier)&&strings.get(token.identifier)=="__int64"){if(short_type||longs)fail("__int64 cannot use short/long modifiers",F::syntax);advance();return unsign?I::unsigned_long_long:I::signed_long_long;}
        if(at(K::kw_char)){if(short_type||longs)fail("char cannot use short/long modifiers",F::syntax);advance();return unsign?I::unsigned_char:sign?I::signed_char:I::char_type;}
        if(at(K::kw_double)){if(sign||unsign||short_type||longs>1)fail("Invalid double type specifier combination",F::syntax);advance();return longs?I::long_double_type:I::double_type;}
        if(at(K::kw_int))advance();else if(!sign&&!unsign&&!short_type&&!longs){I result=I::none;switch(kind()){case K::kw_void:result=I::void_type;break;case K::kw_bool:result=I::bool_type;break;case K::kw_wchar_t:result=I::wchar_type;break;case K::kw_char8_t:result=I::char8_type;break;case K::kw_char16_t:result=I::char16_type;break;case K::kw_char32_t:result=I::char32_type;break;case K::kw_float:result=I::float_type;break;default:fail("Expected supported intrinsic type",F::syntax);}advance();return result;}
        if(longs==2)return unsign?I::unsigned_long_long:I::signed_long_long;
        if(longs==1)return unsign?I::unsigned_long:I::signed_long;
        if(short_type)return unsign?I::unsigned_short:I::signed_short;
        return unsign?I::unsigned_int:I::signed_int;
    }
    T wrap(T t,D k,std::uint64_t n,std::string_view d){T result;require(types.derive(t,k,n,result),d);return result;}
    void qualifiers(bool& c,bool& v){while(at(K::kw_const)||at(K::kw_volatile)){c|=at(K::kw_const);v|=at(K::kw_volatile);advance();}}
    void qualify(resolved_type& t,bool c,bool v){if(t.is_reference&&(c||v))fail("Header Parser V2 cannot cv-qualify a reference type");if(c)t.type=wrap(t.type,D::const_qualified,0,"Header Parser V2 cv-qualified type is invalid");if(v)t.type=wrap(t.type,D::volatile_qualified,0,"Header Parser V2 cv-qualified type is invalid");}
    resolved_type parse_type(identity_ref owner){bool c=false,v=false;qualifiers(c,v);resolved_type out;
        if(replay&&at(K::identifier)){for(const auto& b:replay->bindings)if(b.first==token.identifier){out=b.second;advance();return type_tail(out,c,v);}}
        if(builtin(kind())||(at(K::identifier)&&strings.get(token.identifier)=="__int64"))out.type=types.intrinsic(intrinsic());
        else {const auto name=identifier("Header Parser V2 expected a supported type");auto id=visible(owner,name,identity_kind::type);auto ns=visible(owner,name,identity_kind::namespace_scope);const auto where=loc();auto sc=scalar_name(strings.get(name));
            if(!id&&sc!=I::none){out.type=types.intrinsic(sc);advance();}
            else if(!id&&!ns&&strings.get(name)=="std"){advance();expect(K::scope,"Expected '::' after std");sc=at(K::identifier)?scalar_name(strings.get(token.identifier),true):I::none;if(sc==I::none)fail("Unsupported std scalar type name",F::unsupported);out.type=types.intrinsic(sc);advance();}
            else {if(!id&&!ns)fail("Header Parser V2 named type is unknown");advance();while(take(K::scope)){const auto parent=ns?ns:id;if(!parent)fail("Unknown qualified type scope");const auto part=identifier("Expected qualified type name");id=ids.find(parent,part,identity_kind::type);ns=ids.find(parent,part,identity_kind::namespace_scope);advance();}if(!id)fail("Header Parser V2 named type is unknown");out=at(K::less)?instantiate(id,owner):named_type(id);contribution(id,where,header_contribution_kind::dependency);
            }
        }
        return type_tail(out,c,v);
    }
    resolved_type type_tail(resolved_type out,bool c,bool v){qualifiers(c,v);qualify(out,c,v);
        while(at(K::star)||at(K::ampersand)||at(K::logical_and)){const D k=at(K::star)?D::pointer:at(K::ampersand)?D::lvalue_reference:D::rvalue_reference;if(out.is_reference)fail("Header Parser V2 cannot derive from a reference type");out.type=wrap(out.type,k,0,"Header Parser V2 declarator produces an invalid type");out.indirect=true;out.is_reference=reference(k);advance();if(k==D::pointer){bool pc=false,pv=false;qualifiers(pc,pv);qualify(out,pc,pv);}}
        if(out.named&&!out.complete&&!out.indirect)fail("Header Parser V2 incomplete type cannot be stored by value");return out;
    }
    // V4 supports signed decimal integer expressions. Check every operation
    // before executing it, including INT64_MIN/-1, so there is no signed UB.
    static int precedence(K k)noexcept{return k==K::plus||k==K::minus?1:k==K::star||k==K::slash||k==K::percent?2:0;}
    std::int64_t arithmetic(std::int64_t a,std::int64_t b,K k){constexpr auto hi=(std::numeric_limits<std::int64_t>::max)();constexpr auto lo=(std::numeric_limits<std::int64_t>::min)();bool bad=false;
        switch(k){case K::plus:bad=(b>0&&a>hi-b)||(b<0&&a<lo-b);if(!bad)return a+b;break;case K::minus:bad=(b<0&&a>hi+b)||(b>0&&a<lo+b);if(!bad)return a-b;break;
        case K::star:if(a==0||b==0)return 0;if(a>0)bad=b>0?a>hi/b:b<lo/a;else bad=b>0?a<lo/b:a<hi/b;if(!bad)return a*b;break;
        case K::slash:case K::percent:if(b==0)fail("Division by zero in constant expression");if(!(a==lo&&b==-1))return k==K::slash?a/b:a%b;break;default:break;}
        fail("Constant expression overflows signed 64-bit range");
    }
    std::int64_t expression_tail(std::int64_t value,int minimum,unsigned depth){while(precedence(kind())>=minimum&&precedence(kind())>0){const auto op=kind();const int p=precedence(op);advance();const auto rhs=expression(p+1,depth+1);value=arithmetic(value,rhs,op);}return value;}
    std::int64_t expression(int minimum=1,unsigned depth=0){if(depth>128)fail("Constant expression nesting limit exceeded",F::unsupported);std::int64_t value=0;
        if(at(K::plus)||at(K::minus)){const bool neg=at(K::minus);advance();value=expression(3,depth+1);if(neg){if(value==(std::numeric_limits<std::int64_t>::min)())fail("Constant expression negation overflows");value=-value;}}
        else if(take(K::l_paren)){value=expression(1,depth+1);expect(K::r_paren,"Expected ')' in constant expression");}
        else{const auto n=current_number();if(!n.valid||n.real)fail("Expected an integer constant expression",F::unsupported);if(n.bits>static_cast<std::uint64_t>((std::numeric_limits<std::int64_t>::max)()))fail("Integer constant exceeds signed expression range");value=static_cast<std::int64_t>(n.bits);advance();}return expression_tail(value,minimum,depth);
    }
    void arrays(resolved_type& t){const auto bracket=loc();std::vector<std::uint64_t> dimensions;while(take(K::l_bracket)){const auto n=expression();if(n<=0)fail("Header Parser V2 array bound must be greater than zero");dimensions.push_back(static_cast<std::uint64_t>(n));expect(K::r_bracket,"Header Parser V2 expected ']' after array bound");}if(!dimensions.empty()&&t.is_reference)fail_at(bracket,"Header Parser V2 arrays of references are invalid");for(auto it=dimensions.rbegin();it!=dimensions.rend();++it)t.type=wrap(t.type,D::bounded_array,*it,"Header Parser V2 array declarator produces an invalid type");}
    semantic_value enum_constant(identity_ref owner,identity_ref& result){const auto name=identifier("Expected enum constant");auto id=visible(owner,name,identity_kind::type);auto ns=visible(owner,name,identity_kind::namespace_scope);semantic_value value;const auto unqualified=types.enum_constant(owner,name,false,result,value);const auto where=loc();advance();if(!at(K::scope)){if(!unqualified)fail("Unknown enum constant");contribution(result,where,header_contribution_kind::dependency);return value;}
        while(take(K::scope)){const auto component=identifier("Expected qualified enum name");if(id&&types.enum_constant(id,component,true,result,value)){advance();contribution(result,where,header_contribution_kind::dependency);return value;}const auto parent=ns?ns:id;if(!parent)fail("Unknown qualified enum constant");id=ids.find(parent,component,identity_kind::type);ns=ids.find(parent,component,identity_kind::namespace_scope);advance();if(!at(K::scope))fail("Expected enum value after qualified type");}fail("Unknown enum constant");
    }
    semantic_value scalar(identity_ref owner,identity_ref& enum_owner){if(at(K::identifier))return enum_constant(owner,enum_owner);if(at(K::l_paren)){const auto v=expression();return semantic_value::constant(v<0?V::signed_integer:V::unsigned_integer,static_cast<std::uint64_t>(v));}
        bool neg=false;if(at(K::minus)||at(K::plus)){neg=at(K::minus);advance();}if(at(K::kw_false)||at(K::kw_nullptr)){if(neg)fail("Header Parser V2 boolean/nullptr initializer cannot be negated",F::syntax);advance();return {};}
        if(at(K::kw_true)){if(neg)fail("Header Parser V2 boolean initializer cannot be negated",F::syntax);advance();return semantic_value::constant(V::unsigned_integer,1);}
        const auto n=current_number();if(!n.valid)fail("Header Parser V2 initializer requires a plain decimal numeric or boolean literal",F::unsupported);advance();if(n.real)return semantic_value::constant(V::real,n.bits^(neg?(std::uint64_t{1}<<63):0));
        auto value=semantic_value::constant(neg?V::signed_integer:V::unsigned_integer,neg?std::uint64_t{0}-n.bits:n.bits);
        if(precedence(kind())){const auto max=static_cast<std::uint64_t>((std::numeric_limits<std::int64_t>::max)());if(n.bits>max+(neg?1u:0u))fail("Integer initializer exceeds signed expression range");const auto x=expression_tail(std::bit_cast<std::int64_t>(value.bits()),1,0);value=semantic_value::constant(x<0?V::signed_integer:V::unsigned_integer,static_cast<std::uint64_t>(x));}return value;
    }
    // V4 constructor member lookup: direct declaration shadows inherited names.
    // Two distinct base subobjects are ambiguous, even if the declaration is shared.
    struct field_lookup {T type{};std::vector<semantic_step> path;bool accessible=true,invalid=false;};
    field_lookup constructor_field(identity_ref id,string_id name,unsigned depth=0){
        if(depth>=128)return {{},{},false,true};
        const auto local=types.find_member(id,name);const auto fields=types.members(id);
        if(local!=prepared_types::no_member&&local<fields.size())return {fields[local].type,{{local,semantic_step_kind::member,{}}},depth==0||fields[local].access!=A::private_access,false};
        field_lookup result;const auto parents=types.bases(id);
        for(std::size_t i=0;i<parents.size();++i){auto candidate=constructor_field(parents[i].who,name,depth+1);if(candidate.invalid)return candidate;if(!candidate.type)continue;if(result.type)return {{},{},false,true};candidate.path.insert(candidate.path.begin(),{i,semantic_step_kind::base,{}});candidate.accessible=candidate.accessible&&(depth==0||parents[i].access!=A::private_access);result=std::move(candidate);}return result;
    }
    bool scalar_leaf(T t)const noexcept {const auto* entry=types.find(type_who(t));return t.kind()==semantic_type_kind::intrinsic||(entry&&(entry->kind==semantic_named_kind::enumeration||entry->kind==semantic_named_kind::nominal_scalar));}
    bool aggregate_type(T t)const noexcept {const auto* n=types.find(type_who(t));const auto* d=types.derived(t);return (n&&n->kind==semantic_named_kind::record)||(d&&d->kind==D::bounded_array);}
    void aggregate(identity_ref owner,T target,nested_operand& item,std::vector<nested_operand>& out){
        const auto id=type_who(target);const auto* n=types.find(id);const auto* d=types.derived(target);
        const bool rec=n&&n->kind==semantic_named_kind::record;const bool arr=d&&d->kind==D::bounded_array;const bool designated=at(K::dot);
        const auto fields=types.members(id);const auto extent=arr?d->extent:0;const auto element=arr?d->child:T{};
        if((!rec&&!arr)||(designated&&!rec)||(rec&&!designated&&!types.bases(id).empty()))fail("Unsupported target for aggregate member initializer",F::unsupported);
        std::uint64_t next=0;
        while(!at(K::r_brace)){
            T child;named_step step;
            if(rec){if(designated){expect(K::dot,"Expected a field designator");const auto name=identifier("Expected a field name after '.'");const auto i=types.find_member(id,name);if(i==prepared_types::no_member||i>=fields.size())fail("Unknown aggregate initializer field");if(i<next)fail("Aggregate designators must follow field declaration order");next=static_cast<std::uint64_t>(i)+1;step.name=name;child=fields[i].type;advance();expect(K::assign,"Expected '=' after field designator");}else{if(next>=fields.size())fail("Too many record initializers");const auto& field=fields[static_cast<std::size_t>(next++)];step.name=field.name;child=field.type;}}
            else{if(next>=extent)fail("Too many array initializers");step.index=next++;child=element;}
            if(item.path.size()>=256)fail("Aggregate initializer path exceeds supported depth",F::unsupported);item.path.push_back(step);
            if(take(K::l_brace)){if(!take(K::r_brace))aggregate(owner,child,item,out);}
            else{const auto* shape=types.derived(child);if((shape&&reference(shape->kind))||at(K::ampersand)||at(K::kw_this))fail("V5 Header relative aggregate binding is not migrated",F::unsupported);item.op.value=scalar(owner,item.op.enum_owner);out.push_back(item);item.op.enum_owner={};}
            item.path.pop_back();if(!take(K::comma))break;
        }expect(K::r_brace,"Expected '}' after aggregate member initializer");
    }
    // Opaque parameterized overloads do not supply automatic defaults in V4.
    void balanced(unsigned depth=0){if(depth>=256)fail("Header balanced token nesting exceeds supported depth",F::unsupported);const auto close=at(K::l_paren)?K::r_paren:at(K::l_bracket)?K::r_bracket:K::r_brace;advance();while(!at(close)){if(at(K::invalid)||at(K::r_paren)||at(K::r_bracket)||at(K::r_brace))fail("Unbalanced Header function tokens",F::syntax);if(at(K::l_paren)||at(K::l_bracket)||at(K::l_brace))balanced(depth+1);else advance();}advance();}
    operand ctor_operand(identity_ref owner,header_location l,const std::unordered_map<std::uint32_t,std::uint32_t>& names){operand o;o.location=l;o.explicit_value=true;bool ref_name=false;if(at(K::identifier)){identity_ref e;semantic_value v;ref_name=names.contains(token.identifier.value())||(!types.enum_constant(owner,token.identifier,false,e,v)&&!visible(owner,token.identifier,identity_kind::type)&&!visible(owner,token.identifier,identity_kind::namespace_scope));}
        if(ref_name||at(K::kw_this)){if(take(K::kw_this))expect(K::dot,"Expected '.' after this in reference binding");o.reference_at=loc();o.reference=identifier("Reference initializer must name another member");advance();}else o.value=scalar(owner,o.enum_owner);return o;}
    template<class Direct,class Nested>
    void constructor(identity_ref owner,bool& seen,const std::unordered_map<std::uint32_t,std::uint32_t>& names,Direct direct,Nested nested){
        expect(K::l_paren,"Header Parser V2 expected '(' after constructor name");bool parameterized=!at(K::r_paren),parameter_token=false;
        if(take(K::kw_void)){if(at(K::comma))fail("void must be the only constructor parameter",F::syntax);parameterized=!at(K::r_paren);parameter_token=parameterized;}
        while(!at(K::r_paren)){if(at(K::invalid)||at(K::semicolon)||at(K::r_brace)||at(K::r_bracket))fail("Constructor parameter list is not closed",F::syntax);if(take(K::comma)){if(!parameter_token)fail("Expected constructor parameter",F::syntax);parameter_token=false;}else{parameter_token=true;if(at(K::l_paren)||at(K::l_bracket)||at(K::l_brace))balanced();else advance();}}
        if(parameterized&&!parameter_token)fail("Expected constructor parameter after comma",F::syntax);if(!parameterized){if(seen)fail("Header Parser V2 supports one managed default constructor per record");seen=true;}advance();if(take(K::kw_noexcept)&&at(K::l_paren))balanced();
        if(take(K::semicolon))return;
        if(take(K::assign)){if(parameterized){if(!at(K::kw_default)&&!at(K::kw_delete))fail("Constructor declaration requires '= default' or '= delete'",F::syntax);advance();expect(K::semicolon,"Expected ';' after constructor declaration");}else{expect(K::kw_default,"Header Parser V2 managed constructor supports '= default' only");expect(K::semicolon,"Header Parser V2 expected ';' after '= default'");}return;}
        if(parameterized){if(take(K::colon)){for(;;){identifier("Expected constructor initializer name");advance();while(take(K::scope)){identifier("Expected qualified constructor initializer name");advance();}if(!at(K::l_paren)&&!at(K::l_brace))fail("Expected constructor initializer arguments",F::syntax);balanced();if(!take(K::comma))break;}}if(!at(K::l_brace))fail("Expected constructor body or declaration terminator",F::syntax);balanced();return;}
        if(take(K::colon)){for(;;){const auto l=loc();const auto name=identifier("Header Parser V2 expected constructor member name");advance();if(!at(K::l_paren)&&!at(K::l_brace))fail("Header Parser V2 expected constructor member initializer",F::syntax);const auto close=at(K::l_paren)?K::r_paren:K::r_brace;advance();operand o;o.location=l;if(!at(close))o=ctor_operand(owner,l,names);o.member_initializer=true;expect(close,"Header Parser V2 expected end of constructor member initializer");direct(name,o);if(!take(K::comma))break;}}
        expect(K::l_brace,"Header Parser V2 expected managed constructor body");while(!at(K::r_brace)){if(at(K::invalid))fail("Header Parser V2 managed constructor body is not closed",F::syntax);if(!at(K::identifier))fail("Header Parser V2 constructor body supports direct field assignments only",F::unsupported);nested_operand item;const auto l=loc();item.root=token.identifier;advance();while(at(K::dot)||at(K::l_bracket)){if(item.path.size()>=256)fail("Constructor path exceeds supported depth",F::unsupported);if(take(K::dot)){const auto name=identifier("Invalid nested constructor field path");item.path.push_back({name,0});advance();}else{advance();const bool neg=take(K::minus);const auto n=current_number();if(!n.valid||n.real)fail("Constructor array index requires a decimal integer literal",F::unsupported);item.path.push_back({{},neg?std::uint64_t{0}-n.bits:n.bits});advance();expect(K::r_bracket,"Expected ']' after constructor array index");}}
            expect(K::assign,"Header Parser V2 expected '=' in constructor field assignment");if(at(K::ampersand)||(!item.path.empty()&&at(K::kw_this)))fail("V5 Header relative aggregate binding is not migrated",F::unsupported);item.op=ctor_operand(owner,l,names);item.op.body_assignment=true;if(!item.path.empty()&&item.op.reference)fail("V5 Header relative aggregate binding is not migrated",F::unsupported);expect(K::semicolon,"Header Parser V2 expected ';' after constructor field assignment");if(item.path.empty())direct(item.root,item.op);else nested(std::move(item));
        }advance();
    }
    void publish_path_program(identity_ref owner,const std::vector<resolved_override>& overrides){
        if(overrides.empty())return;
        std::vector<header_path_instruction> program;std::unordered_map<std::uint32_t,std::size_t> slots;
        for(const auto& item:overrides){std::uint32_t path=0;T leaf;require(model.objects.intern_path(types.named(owner),item.steps,path,leaf),"Nested constructor path could not be interned");auto [pos,inserted]=slots.try_emplace(path,program.size());if(inserted)program.push_back({path,item.value});else program[pos->second].value=item.value;}
        auto [prior,inserted]=model.path_programs.try_emplace(owner.value());if(inserted){prior->second=std::move(program);return;}
        // Repeated Header definitions retain V4 conflict policy. Distinct
        // paths can be added; an existing path must have the identical value.
        slots.clear();for(std::size_t i=0;i<prior->second.size();++i)slots.emplace(prior->second[i].path,i);
        for(const auto& item:program){auto [pos,fresh]=slots.try_emplace(item.path,prior->second.size());if(fresh)prior->second.push_back(item);else if(prior->second[pos->second].value!=item.value)fail("Nested constructor default conflicts with Graph");}
    }
    operand initializer(identity_ref owner,T target,bool member,const std::unordered_map<std::uint32_t,std::uint32_t>* names=nullptr,std::vector<nested_operand>* nested=nullptr){operand o;if(!at(K::assign)&&!at(K::l_brace))return o;o.location=loc();take(K::assign);const auto* d=types.derived(target);const bool ref=d&&reference(d->kind);
        if(member&&ref&&at(K::identifier)&&strings.get(token.identifier)=="unconnected"){advance();return o;}
        const bool braces=take(K::l_brace);if(braces&&take(K::r_brace))return o;o.explicit_value=true;
        if(at(K::string_literal)||at(K::raw_string_literal)||at(K::character_literal))fail("V5 Header string/character construction is not migrated",F::unsupported);
        if(braces&&aggregate_type(target)){if(!nested)fail("V5 Header aggregate construction is not migrated",F::unsupported);nested_operand item;item.op.location=o.location;aggregate(owner,target,item,*nested);return o;}
        bool ref_name=false;
        if(at(K::identifier)&&ref){identity_ref e;semantic_value val;const auto n=token.identifier;ref_name=(names&&names->contains(n.value()))||(!types.enum_constant(owner,n,false,e,val)&&!visible(owner,n,identity_kind::type)&&!visible(owner,n,identity_kind::namespace_scope));}
        if(ref&&(ref_name||at(K::kw_this))){if(take(K::kw_this))expect(K::dot,"Expected '.' after this in reference binding");o.reference_at=loc();o.reference=identifier("Reference initializer must name another member");advance();if(at(K::dot)||at(K::l_bracket))fail("V5 Header relative aggregate binding is not migrated",F::unsupported);}
        else{o.value=scalar(owner,o.enum_owner);if(!types.normalize_enum_constant(target,o.enum_owner,o.value)||!compatible(types,target,o.value))fail_at(o.location,"Header Parser V2 member initializer is incompatible with its type");}
        if(braces)expect(K::r_brace,"Header Parser V2 expected '}' after member initializer");return o;
    }
    void typedef_decl(identity_ref owner){advance();auto parsed=parse_type(owner);const auto i=parsed.type.kind()==semantic_type_kind::intrinsic?static_cast<I>(parsed.type.payload()):I::none;if(i<I::bool_type||i>I::long_double_type)fail("Typedef currently supports intrinsic scalar aliases",F::unsupported);const auto l=loc();const auto name=identifier("Expected typedef alias identifier");advance();if(!at(K::semicolon))fail("Expected ';' after typedef",F::syntax);auto id=resolve(owner,name,identity_kind::type,"Typedef identity conflicts with existing semantic identity");if(model.alias(id))fail("Typedef conflicts with a derived-type alias");const auto status=types.define_scalar(id,i,false);if(!succeeded(status)){if(status==server_status::io_error)throw status_failure{status};fail_at(l,"Typedef conflicts with existing type in G");}contribution(id,l,header_contribution_kind::alias);advance();}
    void using_decl(identity_ref owner){advance();if(!at(K::identifier))fail("Expected a using alias declaration",F::unsupported);const auto l=loc();const auto n=token.identifier;advance();expect(K::assign,"Expected '=' in using alias");auto t=parse_type(owner);arrays(t);const auto* d=types.derived(t.type);const bool derived_alias=d&&(d->kind==D::pointer||d->kind==D::bounded_array);I i=I::none;if(t.type.kind()==semantic_type_kind::intrinsic)i=static_cast<I>(t.type.payload());else if(const auto* s=types.find(type_who(t.type));s&&(s->kind==semantic_named_kind::nominal_scalar||s->kind==semantic_named_kind::intrinsic_alias))i=s->storage;
        if(!derived_alias&&(i<I::bool_type||i>I::long_double_type))fail("Using aliases require a scalar, pointer or bounded array type",F::unsupported);
        if(!at(K::semicolon))fail("Expected ';' after using alias",F::syntax);
        const auto id=resolve(owner,n,identity_kind::type,"Using alias identity conflicts");if(template_name(id))fail("Using alias conflicts with a template name");const auto previous=model.alias(id);
        if(derived_alias){if(types.find(id)||(previous&&previous!=t.type))fail("Conflicting derived-type using alias");model.derived_aliases.emplace(id.value(),t.type);}
        else{if(previous)fail("Using alias conflicts with a derived-type alias");const bool repeated=types.find(id)!=nullptr;require(types.define_scalar(id,i,true),"Conflicting using alias");if(repeated)model.warnings.push_back({l});contribution(id,l,header_contribution_kind::alias);}advance();
    }
    void enumeration(identity_ref owner){const auto l=loc();advance();bool scoped=false;if(at(K::kw_class)||at(K::kw_struct)){scoped=true;advance();}if(!at(K::identifier))fail("Named enum required; anonymous enums are unsupported",F::unsupported);const auto id=resolve(owner,token.identifier,identity_kind::type,"Enum identity conflicts with an existing declaration");advance();I underlying=I::signed_int;bool fixed=scoped;if(take(K::colon)){fixed=true;auto t=parse_type(owner);underlying=t.type.kind()==semantic_type_kind::intrinsic?static_cast<I>(t.type.payload()):I::none;if(!integral(underlying))fail("Enum underlying type must be integral");}
        const bool body=at(K::l_brace);if(!body&&!fixed)fail("Unscoped enum forward declaration requires an underlying type");std::vector<semantic_member> names;std::vector<semantic_value> values;auto next=semantic_value::constant(V::unsigned_integer,0);bool overflow=false;
        if(take(K::l_brace)){while(!at(K::r_brace)&&!at(K::invalid)){const auto n=identifier("Expected enumerator name");for(const auto& entry:names)if(entry.name==n)fail("Duplicate enumerator name");if(!scoped){for(auto e:types.enum_types()){const auto* rec=types.find(e);identity_record r;if(e!=id&&rec&&!(rec->enum_flags&1)&&ids.record(e,r)&&r.parent==owner&&types.find_member(e,n)!=prepared_types::no_member)fail("Unscoped enumerator conflicts with an existing name");}if(ids.find(owner,n,identity_kind::type)||ids.find(owner,n,identity_kind::object)||ids.find(owner,n,identity_kind::namespace_scope))fail("Unscoped enumerator conflicts with an existing name");}
            advance();auto value=next;if(take(K::assign)){if(!at(K::plus)&&!at(K::minus)&&!at(K::pp_number))fail("Enumerator requires a decimal integer literal",F::unsupported);const bool neg=at(K::minus);if(neg||at(K::plus))advance();const auto num=current_number();if(!num.valid||num.real)fail("Enumerator requires a decimal integer literal",F::unsupported);if(neg&&num.bits>(std::uint64_t{1}<<63))fail("Enumerator overflows signed 64-bit range");value=semantic_value::constant(neg?V::signed_integer:V::unsigned_integer,neg?std::uint64_t{0}-num.bits:num.bits);advance();}else if(overflow)fail("Implicit enumerator overflows 64-bit range");if(fixed&&!enum_fits(underlying,value))fail("Enumerator is outside its underlying type range");names.push_back({n,types.intrinsic(underlying)});values.push_back(value);overflow=value.kind==V::unsigned_integer&&value.bits()==(std::numeric_limits<std::uint64_t>::max)();next=semantic_value::constant(value.kind==V::signed_integer&&value.bits()!=(std::numeric_limits<std::uint64_t>::max)()?V::signed_integer:V::unsigned_integer,value.bits()+1);if(take(K::comma))continue;if(!at(K::r_brace))fail("Expected ',' or '}' after enumerator",F::syntax);}expect(K::r_brace,"Expected '}' after enum");}
        if(!at(K::semicolon))fail("Expected ';' after enum declaration",F::syntax);
        if(!fixed){bool found=false;for(auto candidate:{I::signed_int,I::unsigned_int,I::signed_long_long,I::unsigned_long_long}){bool fits=true;for(auto value:values)fits&=enum_fits(candidate,value);if(fits){underlying=candidate;found=true;break;}}if(!found)fail("No integral type can represent all enumerators");for(auto& n:names)n.type=types.intrinsic(underlying);}
        if(model.alias(id))fail("Enum conflicts with a derived-type alias");require(types.define_enum(id,underlying,scoped,fixed,body,names,values),"Enum declaration conflicts with an existing type");contribution(id,l,body?header_contribution_kind::definition:header_contribution_kind::declaration);advance();
    }
    identity_ref static_object(identity_ref owner,string_id name) const noexcept{if(!static_scope_name)return {};for(auto current=owner;current;){auto inner=ids.find(current,static_scope_name,identity_kind::namespace_scope);if(inner){const auto id=ids.find(inner,name,identity_kind::object);const auto* obj=model.objects.object(model.objects.find_object(id));if(obj&&(obj->state&semantic_objects::internal_static))return id;}identity_record r;if(!ids.record(current,r))break;current=r.parent;}return {};}
    void static_decl(identity_ref owner){advance();auto t=parse_type(owner);const auto l=loc();const auto name=identifier("Expected Header static object name");advance();arrays(t);if(!t.complete&&!t.indirect)fail("Header static object requires a complete type");auto o=initializer(owner,t.type,false);if(o.reference||o.value.kind==V::object_binding)fail("Header static object initializer requires a scalar constant or zero initialization",F::unsupported);if(!at(K::semicolon))fail("Expected ';' after Header static object",F::syntax);if(!static_scope_name){const auto text="<static-root:"+std::to_string(root_file.value())+">";require(strings.intern(text,static_scope_name),"Header static scope");}const auto inner=resolve(owner,static_scope_name,identity_kind::namespace_scope,"Header static scope");const auto id=resolve(inner,name,identity_kind::object,"Header static object identity");std::uint32_t slot=0;require(model.objects.add_object(id,t.type,semantic_objects::internal_static|(o.explicit_value?semantic_objects::explicit_initial:0),o.value,slot),"Conflicting Header static object declaration");contribution(id,l,header_contribution_kind::object);advance();}
    void bind_member(const std::vector<semantic_member>& members,std::vector<semantic_value>& values,std::uint32_t target,std::uint32_t source,header_location l){const auto* to=types.derived(members[target].type);T from=members[source].type;if(const auto* d=types.derived(from);d&&reference(d->kind))from=d->child;if(!to||!reference(to->kind)||to->child!=from)fail_at(l,"Reference binding type does not match bound member type");values[target]={0,0,source+1,V::member_binding};}
    void record(identity_ref owner,unsigned depth){if(depth>256)fail("Header record nesting exceeds supported depth",F::unsupported);const auto l=loc();const R r=at(K::kw_struct)?R::structure:at(K::kw_class)?R::class_type:R::union_type;advance();if(at(K::l_bracket))fail("V5 Header record attributes are not migrated",F::unsupported);const auto name=identifier("Header Parser V2 expected a record name");auto id=resolve(owner,name,identity_kind::type,"Header Parser V2 record identity could not be resolved");if(model.alias(id))fail("Record conflicts with a derived-type alias");if(template_name(id))fail("Concrete record conflicts with a template name");if(record_families.size()<=id.slot())record_families.resize(static_cast<std::size_t>(id.slot())+1);auto& family=record_families[id.slot()];const auto f=static_cast<std::uint8_t>(r==R::union_type?2:1);if(family&&family!=f)fail("Header Parser V2 record key conflicts with prior declaration");family=f;advance();std::vector<semantic_base> bases;
        if(take(K::colon)){if(r==R::union_type)fail("Union types cannot have base classes");for(;;){A a=default_access(r);bool seen=false,virtual_seen=false;while((!seen&&access_start(kind()))||(!virtual_seen&&at(K::kw_virtual))){if(at(K::kw_virtual)){virtual_seen=true;advance();}else {seen=true;a=access();}}if(virtual_seen)fail("Virtual base classes are not implemented in CXX-CLASS-ABI-V1",F::unsupported);const auto t=parse_type(owner);const auto b=type_who(t.type);const auto* info=types.find(b);if(!info||!info->defined||info->kind!=semantic_named_kind::record||info->record_kind==R::union_type)fail("Base class must name a complete non-union record type");if(std::any_of(bases.begin(),bases.end(),[&](const auto& p){return p.who==b;}))fail("Direct base class is duplicated");bases.push_back({b,a,0,0});if(!take(K::comma))break;}}
        if(at(K::semicolon)){if(!bases.empty())fail("A base-specifier list requires a record definition",F::syntax);contribution(id,l,header_contribution_kind::declaration);advance();return;}
        expect(K::l_brace,"Header Parser V2 expected '{' after record name");require(types.declare_record(id,r),"Header Parser V2 record definition conflicts with G");std::vector<semantic_member> members;std::vector<semantic_value> values;std::unordered_map<std::uint32_t,std::uint32_t> names;
        struct pending {std::uint32_t target;string_id name;header_location at;std::uint32_t generation;};std::vector<pending> waiting;std::unordered_map<std::uint32_t,std::vector<std::size_t>> waiting_by_name;std::unordered_map<std::uint32_t,std::uint32_t> generations;
        std::unordered_map<std::uint32_t,operand> pending_direct;std::unordered_map<std::uint32_t,std::vector<nested_operand>> pending_nested;std::vector<resolved_override> overrides;bool constructor_seen=false;A a=default_access(r);
        auto apply=[&](std::uint32_t target,const operand& o){if(auto generation=generations.find(target);generation!=generations.end())++generation->second;if(!o.reference){if(!types.normalize_enum_constant(members[target].type,o.enum_owner,o.value)||!compatible(types,members[target].type,o.value))fail_at(o.location,"Header Parser V2 construction value is incompatible with its field");values[target]=o.value;return;}
            const auto* ref=types.derived(members[target].type);if(!ref||!reference(ref->kind))fail_at(o.reference_at,"Value construction requires a scalar constant, not a member name",F::unsupported);
            if(auto it=names.find(o.reference.value());it!=names.end())bind_member(members,values,target,it->second,o.reference_at);else{waiting_by_name[o.reference.value()].push_back(waiting.size());waiting.push_back({target,o.reference,o.reference_at,generations.try_emplace(target,1).first->second});values[target]={};}};
        auto direct=[&](string_id name,operand o){if(auto it=names.find(name.value());it!=names.end())apply(it->second,o);else{if(auto prior=pending_direct.find(name.value());prior!=pending_direct.end())o.member_initializer|=prior->second.member_initializer;pending_direct.insert_or_assign(name.value(),o);}};
        auto nested=[&](nested_operand item){auto root=names.find(item.root.value());if(root==names.end()){pending_nested[item.root.value()].push_back(std::move(item));return;}auto t=members[root->second].type;resolved_override result;result.steps.push_back({root->second,semantic_step_kind::member,{}});
            for(const auto& step:item.path){if(step.name){if(t.kind()!=semantic_type_kind::named)fail_at(item.op.location,"Nested constructor path requires direct record fields",F::unsupported);const auto who=type_who(t);const auto* entry=types.find(who);if(!entry||entry->kind!=semantic_named_kind::record)fail_at(item.op.location,"Nested constructor target record is invalid");auto f=constructor_field(who,step.name);if(!f.type||!f.accessible)fail_at(item.op.location,"Nested constructor field does not exist or is inaccessible");result.steps.insert(result.steps.end(),f.path.begin(),f.path.end());t=f.type;}else{const auto* array=types.derived(t);if(!array||array->kind!=D::bounded_array)fail_at(item.op.location,"Constructor array index requires a bounded array");if(step.index>=array->extent)fail_at(item.op.location,"Constructor array index is outside the declared bound");t=array->child;result.steps.push_back({step.index,semantic_step_kind::array_index,{}});}}
            if(!scalar_leaf(t)||!types.normalize_enum_constant(t,item.op.enum_owner,item.op.value)||!compatible(types,t,item.op.value))fail_at(item.op.location,"Nested constructor assignment requires a writable scalar field and scalar constant",F::unsupported);result.value=item.op.value;overrides.push_back(std::move(result));};
        while(!at(K::r_brace)&&!at(K::invalid)){if(take(K::semicolon))continue;if(access_start(kind())){a=access();expect(K::colon,"Header Parser V2 expected ':' after access specifier");continue;}if(at(K::kw_enum)){enumeration(id);continue;}if(at(K::kw_static))fail("Static data members and static methods are not part of the current instance ABI slice",F::unsupported);if(at(K::kw_virtual)||at(K::kw_operator)||at(K::kw_explicit)||at(K::tilde)||at(K::kw_template))fail("V5 Header method/constructor/template grammar is not migrated",F::unsupported);
            if(at(K::kw_struct)||at(K::kw_class)||at(K::kw_union)||at(K::kw_typedef)||at(K::kw_using))fail("V5 Header nested record/alias grammar is not migrated",F::unsupported);
            // A self-pointer is legal; a by-value incomplete type fails in parse_type.
            resolved_type t;if(at(K::identifier)&&token.identifier==name){advance();if(at(K::l_paren)){constructor(id,constructor_seen,names,direct,nested);continue;}contribution(id,loc(),header_contribution_kind::dependency);t=type_tail(named_type(id),false,false);}else t=parse_type(id);bool grouped=false;D group=D::pointer;if(take(K::l_paren)){grouped=true;if(at(K::star))group=D::pointer;else if(at(K::ampersand))group=D::lvalue_reference;else if(at(K::logical_and))group=D::rvalue_reference;else fail("Header Parser V2 grouped data declarator requires *, & or &&",F::unsupported);advance();}
            const auto ml=loc();const auto mn=identifier("Header Parser V2 expected a data-member name");if(replay)for(const auto& b:replay->bindings)if(b.first==mn)fail("Member declaration shadows a template parameter");advance();if(grouped)expect(K::r_paren,"Header Parser V2 expected ')' after grouped declarator name");if(at(K::l_paren))fail("V5 Header member functions are not migrated",F::unsupported);if(t.type==types.intrinsic(I::void_type))fail("A data member cannot have void type");arrays(t);if(grouped){if(t.is_reference)fail("Pointer/reference to reference is not valid C++");t.type=wrap(t.type,group,0,"Header Parser V2 grouped declarator produces an invalid type");}
            if(names.contains(mn.value()))fail_at(ml,"Header Parser V2 data-member name is duplicated");std::vector<nested_operand> aggregate_ops;auto o=initializer(id,t.type,true,&names,&aggregate_ops);if(at(K::comma))fail("Header Parser V2 multiple data declarators are not part of the current Header subset",F::unsupported);expect(K::semicolon,"Header Parser V2 expected ';' after data member");const auto index=static_cast<std::uint32_t>(members.size());names.emplace(mn.value(),index);members.push_back({mn,t.type,a,{}});values.push_back({});if(o.explicit_value||o.reference)apply(index,o);
            for(auto& item:aggregate_ops){item.root=mn;nested(std::move(item));}
            if(auto pending=pending_direct.find(mn.value());pending!=pending_direct.end()){apply(index,pending->second);pending_direct.erase(pending);}
            if(auto group_ops=pending_nested.find(mn.value());group_ops!=pending_nested.end()){auto ops=std::move(group_ops->second);pending_nested.erase(group_ops);for(auto& item:ops)nested(std::move(item));}
            // Resolve only pending forward names; record order and first error are retained.
            if(auto pending_group=waiting_by_name.find(mn.value());pending_group!=waiting_by_name.end()){for(auto i:pending_group->second){auto& p=waiting[i];if(p.generation==generations.at(p.target))bind_member(members,values,p.target,index,p.at);p.name={};}waiting_by_name.erase(pending_group);}
        }
        expect(K::r_brace,"Header Parser V2 expected '}' after record body");
        if(!pending_direct.empty()&&bases.empty()){auto it=std::min_element(pending_direct.begin(),pending_direct.end(),[](const auto& x,const auto& y){return x.second.location.range.offset<y.second.location.range.offset;});fail_at(it->second.location,"Header Parser V2 constructor target is not a field of this record");}
        if(!pending_nested.empty()){const nested_operand* earliest=nullptr;for(const auto& group_ops:pending_nested)for(const auto& item:group_ops.second)if(!earliest||item.op.location.range.offset<earliest->op.location.range.offset)earliest=&item;fail_at(earliest->op.location,"Constructor target is not a field of this record");}
        for(const auto& p:waiting){if(!p.name||p.generation!=generations.at(p.target))continue;const auto object=static_object(id,p.name);const auto* entry=model.objects.object(model.objects.find_object(object));if(!entry)fail_at(p.at,"Reference binding names neither a member nor a visible Header static object");const auto* to=types.derived(members[p.target].type);if(!to||!reference(to->kind)||to->child!=entry->type)fail_at(p.at,"Header static reference binding type mismatch");values[p.target]={0,0,object.value(),V::object_binding};contribution(object,p.at,header_contribution_kind::dependency);}
        if(!at(K::semicolon))fail("Header Parser V2 expected ';' after record definition",F::syntax);require(types.define_record(id,r,members,values,bases),"Header Parser V2 record definition conflicts");
        for(const auto& item:pending_direct){const auto& o=item.second;auto f=constructor_field(id,strings.find(strings.spelling(item.first)));if(!o.body_assignment||o.member_initializer||o.reference||!f.type||!f.accessible)fail_at(o.location,"Header Parser V2 constructor target is not an accessible unambiguous inherited field");if(!scalar_leaf(f.type)||!types.normalize_enum_constant(f.type,o.enum_owner,o.value)||!compatible(types,f.type,o.value)||o.value.kind>V::real)fail_at(o.location,"Inherited constructor assignment requires a scalar constant",F::unsupported);overrides.push_back({std::move(f.path),o.value});}
        publish_path_program(id,overrides);contribution(id,l,header_contribution_kind::definition);advance();
    }
    void scope(identity_ref owner,bool closing,unsigned depth){if(depth>256)fail("Header Parser V2 namespace nesting exceeds supported depth",F::unsupported);while(!at(K::invalid)){if(closing&&take(K::r_brace))return;if(take(K::semicolon))continue;switch(kind()){
        case K::kw_namespace:{advance();const auto n=identifier("Header Parser V2 expected a namespace name");auto id=resolve(owner,n,identity_kind::namespace_scope,"Header Parser V2 namespace identity could not be resolved");advance();expect(K::l_brace,"Header Parser V2 expected '{' after namespace name");scope(id,true,depth+1);break;}
        case K::kw_typedef:typedef_decl(owner);break;case K::kw_using:using_decl(owner);break;case K::kw_enum:enumeration(owner);break;case K::kw_static:static_decl(owner);break;case K::kw_struct:case K::kw_class:case K::kw_union:record(owner,depth);break;
        case K::kw_template:template_decl(owner);break;default:fail("Header Parser V2 token is outside the initial supported grammar",F::unsupported);}}
        if(closing)fail("Header Parser V2 expected closing '}'",F::syntax);
    }
};
}
server_status compile_headers(const project_configuration& cfg,const frontend_physical& physical,const frontend_contextual& contextual,operation_id operation,diagnostic_collection& diagnostics,std::unique_ptr<header_compilation>& out){
    try{auto candidate=std::make_unique<header_compilation>();parser p(*candidate);std::size_t root=0;for(auto id:cfg.headers()){if(root>=contextual.roots().size()||contextual.roots()[root].file!=id)throw rejected{{id,{}},F::semantic,"Header root ordering mismatch"};semantic_token_input input(cfg,physical,contextual,contextual.roots()[root++],candidate->strings);p.root(input,id);}if(root+cfg.sources().size()!=contextual.roots().size())throw rejected{{},F::semantic,"Contextual root count mismatch"};out=std::move(candidate);return server_status::success;}
    catch(const rejected& e){try{if(const auto* file=cfg.find(e.location.file)){const auto s=diagnostics.add_source(file->path,std::string(cfg.snapshot(e.location.file)));emit_compiler_failure(diagnostics,operation,e.kind,diagnostics.locate(s,e.location.range.offset,e.location.range.length),e.detail);}else emit_compiler_failure(diagnostics,operation,e.kind,{},e.detail);}catch(...){return server_status::io_error;}return invalid;}
    catch(const status_failure& e){return e.status;}
    catch(...){return server_status::io_error;}
}
}
