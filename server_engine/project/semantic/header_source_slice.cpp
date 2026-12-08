#include "header_source_slice.hpp"
#include "../../diagnostics/compiler_diagnostics.hpp"
#include <algorithm>
#include <bit>
#include <charconv>
#include <chrono>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <unordered_map>
namespace cw::server {
namespace {
using K=token_kind;
using clock_type=std::chrono::steady_clock;
std::uint64_t key(std::uint32_t a,std::uint32_t b){return (std::uint64_t{a}<<32)|b;}
struct parse_error {slice_location where; std::string_view detail; compiler_failure_kind kind;};
std::uint32_t next_id(std::size_t n){if(n>=UINT32_MAX)throw std::length_error("slice index overflow");return static_cast<std::uint32_t>(n+1);}
struct input {
    frontend_token_cursor cursor;
    slice_metrics& metrics;
    file_id root;
    frontend_semantic_token t{};
    slice_location last{};
    input(const project_configuration& c,const frontend_physical& p,const frontend_contextual& f,const frontend_root& r,slice_metrics& m):cursor(c,p,f,r),metrics(m),root(r.file),last{r.file,{}} {advance();}
    slice_location loc()const{return t.file?slice_location{t.file,{t.physical.offset,t.physical.length}}:last;}
    [[noreturn]] void fail(std::string_view d,compiler_failure_kind k=compiler_failure_kind::semantic)const{throw parse_error{loc(),d,k};}
    void advance(){if(t.file)last={t.file,{t.physical.offset+t.physical.length,0}};t={};if(cursor.next(t)){++metrics.token_decodes;return;}if(!cursor.valid())fail("Invalid contextual token stream",compiler_failure_kind::lexical);t={};}
    bool at(K k)const{return t.physical.kind==k;}
    bool take(K k){if(!at(k))return false;advance();return true;}
    void expect(K k){if(!take(k))fail("Unexpected token in restricted Header/Source slice",compiler_failure_kind::syntax);}
    std::string_view name()const{if(!at(K::identifier))fail("Expected identifier",compiler_failure_kind::syntax);return t.identifier;}
};
struct member_cache_key {std::uint32_t type;std::string_view name;friend bool operator==(const member_cache_key&,const member_cache_key&)=default;};
struct member_cache_hash {std::size_t operator()(const member_cache_key& k)const noexcept{return std::hash<std::string_view>{}(k.name)^(static_cast<std::size_t>(k.type)*0x9e3779b9u);}};
class compiler {
    header_source_slice& m;
    std::unordered_map<std::uint32_t,std::uint32_t> type_names, object_names;
    std::unordered_map<std::string_view,std::uint32_t> type_cache;
    std::unordered_map<member_cache_key,std::uint32_t,member_cache_hash> member_cache;
    std::unordered_map<std::uint64_t,std::size_t> dense_index, explicit_index;
    bool reuse()const{return m.mode==slice_mode::structural_reuse;}
    string_id intern(input& in){string_id id;++m.metrics.string_interns;if(!succeeded(m.strings.intern(in.name(),id)))throw std::bad_alloc();return id;}
    identity_ref who(input& in,string_id name,identity_kind kind){identity_ref id;if(!succeeded(m.identities.resolve(m.identities.root(),name,kind,id)))in.fail("WHO resolution failed");return id;}
    std::uint32_t find_type(input& in,bool cache){auto name=in.name();if(cache&&reuse()){auto hit=type_cache.find(name);if(hit!=type_cache.end()){++m.metrics.type_hits;return hit->second;}}++m.metrics.type_lookups;auto hit=type_names.find(m.strings.find(name).value());if(hit==type_names.end())in.fail("Unknown or incomplete record type");if(cache&&reuse())type_cache.emplace(name,hit->second);return hit->second;}
    std::uint32_t find_object(input& in){auto hit=object_names.find(m.strings.find(in.name()).value());if(hit==object_names.end())in.fail("Unknown object");return hit->second;}
    std::uint32_t lookup_member(std::uint32_t type,string_id id)const{for(auto t=type;t;t=m.types[t-1].base)for(auto member:m.types[t-1].members)if(m.members[member-1].name==id)return member;return 0;}
    std::uint32_t find_member(input& in,std::uint32_t type,bool cache){auto n=in.name();member_cache_key k{type,n};if(cache&&reuse()){auto hit=member_cache.find(k);if(hit!=member_cache.end()){++m.metrics.member_hits;return hit->second;}}++m.metrics.member_lookups;auto id=lookup_member(type,m.strings.find(n));if(!id)in.fail("Unknown member");if(cache&&reuse())member_cache.emplace(k,id);return id;}
    // V4 Header prepared numbers round an f/F literal to float before promotion.
    // V4 Source scalar_constant parses the entire token as double, with no suffix.
    std::uint64_t literal(input& in,slice_scalar type,bool header){
        if(!in.at(K::pp_number))in.fail("Only decimal scalar literals supported by this slice",compiler_failure_kind::unsupported);
        auto s=in.t.spelling;std::uint64_t bits=0;
        if(type==slice_scalar::integer){
            std::int32_t v=0;auto result=std::from_chars(s.data(),s.data()+s.size(),v);
            if(s.empty()||(s.size()>1&&s.front()=='0')||result.ec!=std::errc{}||result.ptr!=s.data()+s.size())in.fail("Unsupported integer literal",compiler_failure_kind::unsupported);
            bits=static_cast<std::uint64_t>(v);
        }else{
            if(s.empty()||s.find_first_of(".eE")==std::string_view::npos)in.fail("Only real decimal literals supported for float in this slice",compiler_failure_kind::unsupported);
            const bool single=header&&(s.back()=='f'||s.back()=='F');
            if(single)s.remove_suffix(1);
            double v=0;
            if(single){
                float rounded=0;auto r=std::from_chars(s.data(),s.data()+s.size(),rounded,std::chars_format::general);
                if(r.ec!=std::errc{}||r.ptr!=s.data()+s.size()||!std::isfinite(rounded))in.fail("Invalid Header floating literal",compiler_failure_kind::unsupported);
                v=rounded;
            }else{
                auto r=std::from_chars(s.data(),s.data()+s.size(),v,std::chars_format::general);
                if(r.ec!=std::errc{}||r.ptr!=s.data()+s.size()||!std::isfinite(v))in.fail(header?"Invalid Header floating literal":"Invalid floating literal",compiler_failure_kind::unsupported);
            }
            bits=std::bit_cast<std::uint64_t>(v);
        }
        in.advance();return bits;
    }
    void validate_binding(input& in,std::uint32_t target,std::uint32_t source){const auto& a=m.members[target-1];const auto& b=m.members[source-1];if(!a.reference||b.reference||a.scalar!=b.scalar)in.fail("Incompatible scalar reference binding");}
    void header_decl(input& in){auto where=in.loc();if(!in.take(K::kw_struct))in.fail("Only struct definitions supported by this slice",compiler_failure_kind::unsupported);auto name=intern(in);if(type_names.contains(name.value()))in.fail("Duplicate type");auto id=who(in,name,identity_kind::type);in.advance();std::uint32_t base=0;if(in.take(K::colon)){(void)in.take(K::kw_public);base=find_type(in,false);in.advance();}in.expect(K::l_brace);auto type=next_id(m.types.size());m.types.push_back({id,base,{},{},where});auto& record=m.types.back();if(base)record.program=m.types[base-1].program;
        while(!in.at(K::r_brace)){slice_scalar scalar;if(in.take(K::kw_int))scalar=slice_scalar::integer;else if(in.take(K::kw_float))scalar=slice_scalar::real;else in.fail("Only int/float scalar members supported by this slice",compiler_failure_kind::unsupported);bool reference=in.take(K::ampersand);auto loc=in.loc();auto member_name=intern(in);if(lookup_member(type,member_name))in.fail("Member shadowing or duplicate member outside slice",compiler_failure_kind::unsupported);auto member=next_id(m.members.size());m.members.push_back({member_name,type,scalar,reference,loc});record.members.push_back(member);in.advance();if(in.take(K::assign)){slice_rule rule{member,0,0,loc};if(reference){// Bare Header reference initializers resolve local members, not inherited
                    // fields (V4 header_parser_v2.cpp, references.waiting). Static and
                    // forward-local operands remain outside this restricted slice.
                    const auto name_id=m.strings.find(in.name());
                    for(auto own:record.members)if(m.members[own-1].name==name_id){rule.referent=own;break;}
                    if(!rule.referent){
                        if(base&&lookup_member(base,name_id))in.fail("Reference binding names neither a member nor a visible Header static object");
                        in.fail("Forward or static Header reference operand outside slice",compiler_failure_kind::unsupported);
                    }
                    validate_binding(in,member,rule.referent);in.advance();}else rule.bits=literal(in,scalar,true);record.program.push_back(rule);++m.metrics.prepared_rules;}else if(reference)in.fail("Uninitialized reference outside slice",compiler_failure_kind::unsupported);in.expect(K::semicolon);}
        in.expect(K::r_brace);in.expect(K::semicolon);type_names.emplace(name.value(),type);
    }
    void put_dense(slice_operation op){const auto k=key(op.object,op.member);auto [it,inserted]=dense_index.emplace(k,m.dense.size());if(inserted)m.dense.push_back(op);else m.dense[it->second]=op;}
    void object_decl(input& in,std::uint32_t type){auto where=in.loc();auto name=intern(in);if(object_names.contains(name.value()))in.fail("Duplicate object");auto id=who(in,name,identity_kind::object);in.advance();in.expect(K::semicolon);const auto obj=next_id(m.objects.size());m.objects.push_back({id,type,where});object_names.emplace(name.value(),obj);if(m.mode==slice_mode::direct){for(const auto& r:m.types[type-1].program)put_dense({obj,r.target,r.referent?obj:0,r.referent,r.bits,r.where});}}
    void assignment(input& in,std::uint32_t object){in.expect(K::dot);auto where=in.loc();auto member=find_member(in,m.objects[object-1].type,true);const auto& target=m.members[member-1];in.advance();in.expect(K::assign);slice_operation op{object,member,0,0,0,where};if(target.reference){op.source_object=find_object(in);in.advance();in.expect(K::dot);op.source_member=find_member(in,m.objects[op.source_object-1].type,true);validate_binding(in,member,op.source_member);in.advance();}else op.bits=literal(in,target.scalar,false);in.expect(K::semicolon);const auto k=key(object,member);if(explicit_index.contains(k))throw parse_error{where,"Repeated explicit assignment outside slice (V4 warning contract deferred)",compiler_failure_kind::unsupported};explicit_index.emplace(k,m.exceptions.size());++m.metrics.explicit_operations;if(m.mode==slice_mode::direct)put_dense(op);else m.exceptions.push_back(op);}
public:
    explicit compiler(header_source_slice& model):m(model){}
    void headers(input& in){while(!in.at(K::invalid))header_decl(in);}
    void sources(input& in){while(!in.at(K::invalid)){
        // A single lookahead distinguishes declaration from assignment, even if
        // an object and a type have the same spelling. Cursor does not rewind.
        auto first=in.t; if(!in.at(K::identifier))in.fail("Only named record objects and scalar assignments supported by this slice",compiler_failure_kind::unsupported);in.advance();auto following=in.t;in.t=first;
        if(following.physical.kind==K::identifier){auto type=find_type(in,true);in.t=following;object_decl(in,type);}
        else if(following.physical.kind==K::dot){auto obj=find_object(in);in.t=following;assignment(in,obj);}
        else in.fail("Unsupported Source declaration or assignment",compiler_failure_kind::unsupported);
    }}
};
}
server_status compile_header_source_slice(const project_configuration& c,const frontend_physical& p,const frontend_contextual& f,operation_id op,diagnostic_collection& d,slice_mode mode,std::unique_ptr<header_source_slice>& output){
    try{auto candidate=std::make_unique<header_source_slice>(mode);compiler cc(*candidate);auto started=clock_type::now();std::size_t roots=0;
        for(auto id:c.headers()){if(roots>=f.roots().size()||f.roots()[roots].file!=id)throw parse_error{{id,{}},"Header root ordering mismatch",compiler_failure_kind::semantic};input in(c,p,f,f.roots()[roots++],candidate->metrics);cc.headers(in);}candidate->metrics.header_ms=std::chrono::duration<double,std::milli>(clock_type::now()-started).count();started=clock_type::now();
        for(auto id:c.sources()){if(roots>=f.roots().size()||f.roots()[roots].file!=id)throw parse_error{{id,{}},"Source root ordering mismatch",compiler_failure_kind::semantic};input in(c,p,f,f.roots()[roots++],candidate->metrics);cc.sources(in);}if(roots!=f.roots().size())throw parse_error{{},"Unexpected contextual roots",compiler_failure_kind::semantic};candidate->metrics.source_ms=std::chrono::duration<double,std::milli>(clock_type::now()-started).count();candidate->metrics.dense_operations=candidate->dense.size();output=std::move(candidate);return server_status::success;
    }catch(const parse_error& e){if(auto file=c.find(e.where.file)){auto id=d.add_source(file->path,std::string(c.snapshot(e.where.file)));emit_compiler_failure(d,op,e.kind,d.locate(id,e.where.range.offset,e.where.range.length),e.detail);}else emit_compiler_failure(d,op,e.kind,{},e.detail);return server_status::project_configuration_invalid;}catch(...){return server_status::io_error;}}
std::vector<slice_operation> expand_slice_operations(const header_source_slice& m){if(m.mode==slice_mode::direct)return m.dense;std::vector<slice_operation> out;std::unordered_map<std::uint64_t,std::size_t> overrides;for(std::size_t i=0;i<m.exceptions.size();++i)overrides.emplace(key(m.exceptions[i].object,m.exceptions[i].member),i);std::vector<bool> used(m.exceptions.size());for(std::size_t i=0;i<m.objects.size();++i){auto obj=static_cast<std::uint32_t>(i+1);for(const auto& r:m.types[m.objects[i].type-1].program){auto found=overrides.find(key(obj,r.target));if(found!=overrides.end()){out.push_back(m.exceptions[found->second]);used[found->second]=true;}else out.push_back({obj,r.target,r.referent?obj:0,r.referent,r.bits,r.where});}}for(std::size_t i=0;i<m.exceptions.size();++i)if(!used[i])out.push_back(m.exceptions[i]);return out;}
}
