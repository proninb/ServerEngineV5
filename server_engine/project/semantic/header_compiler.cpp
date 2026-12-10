#include "header_compiler.hpp"
#include "binding_priority20b4.hpp"
#include "../../diagnostics/compiler_diagnostics.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <chrono>
#include <deque>
#include <limits>
#include <string>
#include <sstream>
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
struct selector_range {std::uint32_t begin=0,count=0;explicit operator bool() const noexcept{return count!=0;}};
struct operand {semantic_value value;identity_ref enum_owner;string_id reference;header_location reference_at,location;bool explicit_value=false,member_initializer=false,body_assignment=false;selector_range relative{};bool address=false;std::span<const std::uint8_t> bytes;};
struct named_step {
    std::uint64_t index=0;string_id name{};bool invalid=false;
    named_step()=default;
    named_step(string_id n,std::uint64_t i,bool bad=false):index(i),name(n),invalid(bad){}
};
static_assert(sizeof(named_step)==16);
struct binding_draft {selector_range target,referent;identity_ref static_referent;header_location location;bool address=false;T target_type{};};
struct nested_operand {string_id root;std::vector<named_step> path;operand op;};
struct resolved_override {selector_range steps;semantic_value value;T leaf;};
struct aggregate_value {selector_range steps;semantic_value value;T leaf;identity_ref enum_owner;bool accessible;};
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
// Runtime ABI checks remain outside Header compilation.
bool const_char_pointer(const prepared_types& types,T t) noexcept {
    while(const auto* d=types.derived(t)){if(!cv(d->kind))break;t=d->child;}
    const auto* pointer=types.derived(t);if(!pointer||pointer->kind!=D::pointer)return false;
    t=pointer->child;bool c=false;while(const auto* d=types.derived(t)){if(!cv(d->kind))break;c|=d->kind==D::const_qualified;t=d->child;}
    return c&&t==types.intrinsic(I::char_type);
}
semantic_value char_value(std::uint8_t b) noexcept {return b<128?semantic_value::constant(V::unsigned_integer,b):semantic_value::constant(V::signed_integer,static_cast<std::uint64_t>(static_cast<std::int64_t>(b)-256));}
bool compatible(const prepared_types& types,T t,semantic_value value) noexcept {
    while(const auto* d=types.derived(t)){
        if(cv(d->kind)){t=d->child;continue;}
        if(reference(d->kind))return value.kind==V::zero||value.kind==V::member_binding||value.kind==V::object_binding;
        if(d->kind==D::pointer)return value.kind==V::zero||(integer(value)&&value.bits()==0)||(value.kind==V::object_binding&&const_char_pointer(types,t));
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
// Append-only local declaration index. Ordinals remain in members, not the
// table. No node allocation per member and no persistent index in G.
class record_name_index final {
    struct entry {std::uint32_t first=0,second=0;};
    std::array<entry,32> small{};
    std::vector<entry> large;
    std::size_t count=0;
    [[nodiscard]] std::span<entry> slots() noexcept {return large.empty()?std::span<entry>{small}:std::span<entry>{large};}
    [[nodiscard]] std::span<const entry> slots()const noexcept {return large.empty()?std::span<const entry>{small}:std::span<const entry>{large};}
    static std::size_t position(std::span<const entry> table,std::uint32_t name) noexcept {
        auto hash=name;hash^=hash>>16;hash*=0x7feb352du;hash^=hash>>15;
        auto i=static_cast<std::size_t>(hash)&(table.size()-1);
        while(table[i].first&&table[i].first!=name)i=(i+1)&(table.size()-1);
        return i;
    }
public:
    // Only scratch: no declaration identity survives the record boundary.
    void reset() noexcept {
        if(large.size()>4096)std::vector<entry>{}.swap(large);
        std::fill(small.begin(),small.end(),entry{});
        std::fill(large.begin(),large.end(),entry{});count=0;
    }
    std::size_t capacity_bytes() const noexcept {return large.capacity()*sizeof(entry);}
    const entry* end()const noexcept{return nullptr;}
    const entry* find(std::uint32_t name)const noexcept {if(!name)return nullptr;const auto table=slots();const auto& e=table[position(table,name)];return e.first?&e:nullptr;}
    bool contains(std::uint32_t name)const noexcept{return find(name)!=nullptr;}
    // Caller already diagnosed duplicates before parsing the initializer.
    bool emplace(std::uint32_t name,std::uint32_t ordinal){
        bool grew=false;
        if(!name)throw status_failure{invalid};
        auto table=slots();
        if(count>=table.size()/2){
            if(table.size()>(std::numeric_limits<std::size_t>::max)()/2)throw status_failure{server_status::io_error};
            std::vector<entry> next(table.size()*2);
            for(const auto& e:table)if(e.first)next[position(next,e.first)]=e;
            large.swap(next);table=slots();grew=true;
        }
        auto& e=table[position(table,name)];if(e.first)throw status_failure{invalid};
        e={name,ordinal};++count;return grew;
    }
};
struct phase_clock final {
    using clock=std::chrono::steady_clock;
    std::uint64_t* elapsed;
    clock::time_point start;
    explicit phase_clock(std::uint64_t* out) noexcept:elapsed(out),start(out?clock::now():clock::time_point{}){}
    ~phase_clock(){if(elapsed)*elapsed+=static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(clock::now()-start).count());}
};
class parser final {
public:
    explicit parser(header_compilation& m,const project_configuration& c,const frontend_contextual& f,std::string* report,header_execution_profile* metrics):model(m),types(m.types),ids(m.identities),strings(m.strings),config(c),contextual(f),conflict_report(report),profile(metrics){}
    void finish(){phase_clock clock(profile?&profile->pending_ns:nullptr);resolve_pending_bindings();
        if(profile){for(const auto& f:record_frames)profile->record_scratch_bytes+=f.capacity_bytes();profile->record_scratch_bytes+=string_buffer.capacity()+override_prefixes.capacity()*sizeof(std::uint64_t)+override_slots.capacity()*sizeof(override_entry)+construction_shapes.capacity()*sizeof(construction_shape_entry);}}

    void root(semantic_token_input& stream,file_id file){input=&stream;root_file=file;token={};last={file,{}};static_scope_name={};invalidate_static_lookup();cpp_depth=0;cpp_boundary=true;stream.configure_reuse(this,&parser::reuse_dispatch);advance();scope(ids.root(),false,0);if(!captures.empty())throw status_failure{invalid};}
    // Finish Header diagnostics before starting Source. New specializations
    // may produce new pending bindings; already committed ones must not replay.
    void finish_header_phase(){finish();pending_bindings.clear();source_phase=true;}
    void finish_source_phase(){source_validate_externs();resolve_pending_bindings();pending_bindings.clear();}
    void source_root(semantic_token_input& stream,file_id file){
        input=&stream;root_file=file;token={};last={file,{}};static_scope_name={};invalidate_static_lookup();cpp_depth=0;cpp_boundary=true;
        // No Header include reuse callback in Source: every Source declaration
        // must execute in root order, even if it repeats a prior physical file.
        advance();source_scope(ids.root(),false,0);
    }

private:
    header_compilation& model;prepared_types& types;identity_space& ids;string_table& strings;
    const project_configuration& config;const frontend_contextual& contextual;std::string* conflict_report;header_execution_profile* profile;
    struct reuse_item {file_id include{};std::uint32_t contribution=0;};
    static_assert(sizeof(reuse_item)==8);
    struct reuse_capture {std::uint32_t occurrence;bool eligible;std::vector<reuse_item> tape;};
    struct reuse_entry {std::vector<reuse_item> tape;};
    std::unordered_map<std::uint32_t,reuse_entry> reuse_cache;
    std::vector<reuse_capture> captures;
    unsigned cpp_depth=0;bool cpp_boundary=true;
    bool source_phase=false;
    void invalidate_reuse() noexcept {for(auto& c:captures)c.eligible=false;}
    // Compare ordered direct includes against the captured semantic tape. The
    // actual contextual occurrence tree already accounts for per-root once
    // state, including a child that was skipped in one root but entered in another.
    // Only replay complete, eligible, immutable subtrees; no name remapping.
    bool reuse_walk(std::uint32_t occ,bool publish,unsigned depth=0){
        if(depth>=256||occ>=contextual.occurrences().size())return false;
        const auto& o=contextual.occurrences()[occ];const auto events=contextual.reuse_events();
        if(o.first_event==no_project_node||o.end_event>=events.size()||o.first_event>=o.end_event||!events[o.first_event].value||!events[o.end_event].value)return false;
        const auto entry=reuse_cache.find(o.file.value());if(entry==reuse_cache.end())return false;
        auto pos=std::size_t{o.first_event}+1;const auto end=std::size_t{o.end_event};
        for(const auto& item:entry->second.tape){
            if(!item.include){if(item.contribution>=model.contributions.size())return false;if(publish){auto c=model.contributions[item.contribution];c.root=root_file;model.contributions.push_back(c);}continue;}
            if(pos>=end||events[pos].kind!=frontend_reuse_kind::include||events[pos].occurrence!=occ||events[pos].value!=item.include.value())return false;
            ++pos;
            if(pos<end&&events[pos].kind==frontend_reuse_kind::begin){
                const auto child=events[pos].occurrence;
                if(child>=contextual.occurrences().size())return false;
                const auto& child_occ=contextual.occurrences()[child];
                if(child_occ.parent!=occ||child_occ.file!=item.include||child_occ.end_event>=end||!reuse_walk(child,publish,depth+1))return false;
                pos=std::size_t{child_occ.end_event}+1;
            }
        }
        return pos==end;
    }
    static server_status reuse_dispatch(void* context,const frontend_reuse_event& e,bool& skipped) noexcept {
        try {static_cast<parser*>(context)->reuse_event(e,skipped);return server_status::success;}
        catch(const status_failure& ex){return ex.status;}catch(...){return server_status::io_error;}
    }
    void reuse_event(const frontend_reuse_event& e,bool& skipped){
        const auto& o=contextual.occurrences()[e.occurrence];
        switch(e.kind){
        case frontend_reuse_kind::begin:{
            const bool eligible=e.value&&cpp_depth==0&&cpp_boundary&&(captures.empty()||captures.back().eligible);
            if(eligible&&reuse_walk(e.occurrence,false)){
                if(!reuse_walk(e.occurrence,true))throw status_failure{invalid};
                ++model.header_reuse_hits;model.header_reuse_runs_skipped+=contextual.reuse_events()[o.end_event].run-e.run;skipped=true;return;
            }
            captures.push_back({e.occurrence,eligible,{}});return;
        }
        case frontend_reuse_kind::end:{
            if(captures.empty()||captures.back().occurrence!=e.occurrence)throw status_failure{invalid};
            auto c=std::move(captures.back());captures.pop_back();
            if(c.eligible&&e.value&&cpp_depth==0&&cpp_boundary){
                if(reuse_cache.try_emplace(o.file.value(),reuse_entry{std::move(c.tape)}).second)++model.header_reuse_captures;
            }else if(!captures.empty())captures.back().eligible=false;
            return;
        }
        case frontend_reuse_kind::include:
            if(captures.empty()||captures.back().occurrence!=e.occurrence)throw status_failure{invalid};
            if(captures.back().eligible)captures.back().tape.push_back({file_id{e.value},{}});
            return;
        case frontend_reuse_kind::macro_write:invalidate_reuse();return;
        }
    }
    // Record-local selector scratch (nested template replay is stack scoped).
    // Only unresolved/error candidates survive a record boundary.
    std::vector<named_step> selectors,pending_selectors;
    std::vector<semantic_step> typed_targets,pending_typed_targets;
    struct pending_binding {identity_ref owner;std::size_t index;binding_draft draft;};
    std::vector<pending_binding> pending_bindings;
    std::vector<semantic_step> target_steps,referent_steps,index_ancestry,index_selected,base_steps;
    struct pending_member {std::uint32_t target;string_id name;header_location at;std::uint32_t generation;};
    // Stable addresses across nested template instantiation; frames never alias
    // an active caller. All logical sizes reset, only capacity survives.
    struct record_scratch {
        record_name_index names;
        std::vector<semantic_base> bases;
        std::vector<semantic_member> members;
        std::vector<semantic_value> values;
        std::vector<pending_member> waiting;
        std::vector<resolved_override> overrides;
        std::vector<semantic_step> override_steps,override_scratch,aggregate_target;
        std::vector<std::uint8_t> override_bytes;
        std::vector<aggregate_value> aggregate_ops;
        std::vector<binding_draft> bindings;
        void reset(){names.reset();bases.clear();members.clear();values.clear();waiting.clear();overrides.clear();override_steps.clear();override_scratch.clear();aggregate_target.clear();override_bytes.clear();aggregate_ops.clear();bindings.clear();}
        std::size_t capacity_bytes()const noexcept {
            return names.capacity_bytes()+bases.capacity()*sizeof(semantic_base)+members.capacity()*sizeof(semantic_member)+values.capacity()*sizeof(semantic_value)+waiting.capacity()*sizeof(pending_member)+overrides.capacity()*sizeof(resolved_override)+(override_steps.capacity()+override_scratch.capacity()+aggregate_target.capacity())*sizeof(semantic_step)+override_bytes.capacity()+aggregate_ops.capacity()*sizeof(aggregate_value)+bindings.capacity()*sizeof(binding_draft);
        }
    };
    std::deque<record_scratch> record_frames;
    std::size_t active_frames=0;
    struct frame_guard {std::size_t& active;~frame_guard(){--active;}};
    record_scratch& acquire_record(){
        if(active_frames==record_frames.size()){record_frames.emplace_back();if(profile)++profile->record_scratch_frames;}
        else{record_frames[active_frames].reset();if(profile)++profile->record_scratch_reuses;}
        return record_frames[active_frames++];
    }
    std::vector<std::uint8_t> string_buffer;
    struct override_entry {std::uint64_t hash=0;std::size_t index=0;};
    std::vector<override_entry> override_slots;
    std::vector<std::uint64_t> override_prefixes;
    struct construction_shape_entry {std::uint64_t hash=0;identity_ref owner;};
    // Bounded parser-local shape directory. A sparse fingerprint is only a
    // candidate filter; every instruction and every selector must match.
    std::vector<construction_shape_entry> construction_shapes;

    template<class Step> struct selector_frame {std::vector<Step>& arena;std::size_t mark;~selector_frame(){arena.resize(mark);}};
    template<class Step> static selector_range append_selectors(std::vector<Step>& arena,std::span<const Step> items){
        if(items.size()>(std::numeric_limits<std::uint32_t>::max)()-arena.size())throw status_failure{server_status::io_error};
        const auto start=static_cast<std::uint32_t>(arena.size());arena.insert(arena.end(),items.begin(),items.end());return {start,static_cast<std::uint32_t>(items.size())};
    }
    template<class Step> static std::span<const Step> select(const std::vector<Step>& arena,selector_range r){return std::span<const Step>{arena}.subspan(r.begin,r.count);}
    void note_selector_peak(){model.binding_selector_peak=std::max(model.binding_selector_peak,selectors.size()+pending_selectors.size()+typed_targets.size()+pending_typed_targets.size());}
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
    string_id replay_literal{};
    number replay_number{};
    unsigned template_depth=0;
    // V4 remembers the class/union family of WHO-only forward declarations.
    std::vector<std::uint8_t> record_families;
    header_location loc()const noexcept{return token.source.file?header_location{token.source.file,{token.source.physical.offset,token.source.physical.length}}:last;}
    [[noreturn]] void fail(std::string_view detail,F kind=F::semantic)const{throw rejected{loc(),kind,detail};}
    [[noreturn]] static void fail_at(header_location l,std::string_view d,F k=F::semantic){throw rejected{l,k,d};}
    void require(server_status s,std::string_view d){if(succeeded(s))return;if(s==server_status::io_error)throw status_failure{s};fail(d);}
    void advance(){if(token.source.file)last={token.source.file,{token.source.physical.offset+token.source.physical.length,0}};if(replay){if(profile)++profile->replay_tokens;token={};replay_number={};replay_literal={};header_template_token t;if(replay->read(t)){token.source.file=t.location.file;token.source.physical.kind=t.kind;token.source.physical.offset=t.location.range.offset;token.source.physical.length=t.location.range.length;token.identifier=t.identifier;replay_literal=t.literal;replay_number={t.numeric!=0,t.numeric==2,t.bits};}return;}
        if(token.source.file){const auto k=kind();if(k==K::kw_namespace)invalidate_reuse();if(k==K::l_brace)++cpp_depth;else if(k==K::r_brace&&cpp_depth)--cpp_depth;cpp_boundary=cpp_depth==0&&k==K::semicolon;}
        const auto s=input->next(token);if(!succeeded(s))throw status_failure{s};}
    K kind()const noexcept{return token.source.physical.kind;}
    bool at(K k)const noexcept{return kind()==k;}
    bool take(K k){if(!at(k))return false;advance();return true;}
    void expect(K k,std::string_view d){if(!take(k))fail(d,F::syntax);}
    string_id identifier(std::string_view d)const {if(!at(K::identifier)||!token.identifier)fail(d,F::syntax);return token.identifier;}
    number current_number()const noexcept{return at(K::pp_number)?(replay?replay_number:decode_number(token.source.spelling)):number{};}
    header_template_token capture(){const auto n=current_number();header_template_token result{n.bits,loc(),token.identifier,kind(),static_cast<std::uint8_t>(n.valid?(n.real?2:1):0)};
        if(at(K::string_literal)||at(K::raw_string_literal)||at(K::character_literal))require(strings.intern(token.source.spelling,result.literal),"Template literal spelling");return result;}
    void template_close(){if(at(K::shift_right)){token.source.physical.kind=K::greater;return;}expect(K::greater,"Expected '>' after template arguments");}
    resolved_type named_type(identity_ref id){resolved_type out;if(auto alias=model.alias(id))out.type=alias;else if(const auto* t=types.find(id);t&&t->kind==semantic_named_kind::intrinsic_alias)out.type=types.intrinsic(t->storage);else{out.named=true;const auto* entry=types.find(id);out.complete=entry&&entry->defined;out.type=types.named(id);}return out;}
    bool template_name(identity_ref id)const{return model.templates.contains(id.value());}
    bool type_key(T t,std::string& key,unsigned depth=0){
        if(depth>128||key.size()>65536)return false;
        if(t.kind()==semantic_type_kind::intrinsic){static constexpr std::string_view names[]={"?","void","bool","char","signed char","unsigned char","wchar_t","char8_t","char16_t","char32_t","short","unsigned short","int","unsigned int","long","unsigned long","long long","unsigned long long","float","double","long double","nullptr_t"};if(t.payload()>=std::size(names))return false;key+=names[t.payload()];return true;}
        if(const auto* d=types.derived(t)){static constexpr std::string_view names[]={"const(","volatile(","ptr(","lref(","rref(","array(","unsized("};const auto copy=*d;key+=names[static_cast<unsigned>(copy.kind)];if(!type_key(copy.child,key,depth+1))return false;if(copy.kind==D::bounded_array){key+=',';key+=std::to_string(copy.extent);}key+=')';return true;}
        auto id=type_who(t);if(!types.find(id))return false;std::vector<string_id> parts;while(id&&id!=ids.root()){identity_record r;if(!ids.record(id,r))return false;parts.push_back(r.name);id=r.parent;}for(auto it=parts.rbegin();it!=parts.rend();++it){key+="::";key+=strings.get(*it);}return true;
    }
    // One-argument specializations: reuse only a previously successful exact key.
    // Multi-argument and explicit-specialization resolution retain the original path.
    struct template_hit {identity_ref definition{};std::uint64_t argument=0;identity_ref specialization{};};
    std::array<template_hit,1024> template_hits{};
    template_hit& template_hit_slot(identity_ref def,std::uint64_t argument) noexcept {
        auto h=argument^(std::uint64_t{def.value()}*0x9e3779b97f4a7c15ULL);h^=h>>33;h*=0xff51afd7ed558ccdULL;h^=h>>33;
        return template_hits[static_cast<std::size_t>(h)&(template_hits.size()-1)];
    }
    // Source context switching occurs only on actual specialization replay.
    // Never put this guard or its cleanup on the ordinary Header replay stack.
    template<class Execute>
#if defined(_MSC_VER)
    __declspec(noinline)
#elif defined(__GNUC__) || defined(__clang__)
    __attribute__((noinline))
#endif
    void replay_source_definition(file_id definition_root,Execute& execute){
        struct definition_root_guard{parser& p;file_id root;string_id static_name;
            ~definition_root_guard(){p.root_file=root;p.static_scope_name=static_name;p.invalidate_static_lookup();}
        } saved_context{*this,root_file,static_scope_name};
        root_file=definition_root;
        static_scope_name=strings.find("<static-root:"+std::to_string(root_file.value())+">");
        invalidate_static_lookup();
        execute();
    }
    [[noreturn]]
#if defined(_MSC_VER)
    __declspec(noinline)
#elif defined(__GNUC__) || defined(__clang__)
    __attribute__((noinline))
#endif
    void unknown_type(identity_ref,string_id){
        if(source_phase&&!replay){
            fail("Source object must be declared before use (or declared extern)");
        }
        fail("Header Parser V2 named type is unknown");
    }
    resolved_type instantiate(identity_ref& id,identity_ref argument_scope,bool resolve_only=false){
        const auto found=model.templates.find(id.value());if(found==model.templates.end())fail("Type is not a visible template");const auto* def=&found->second;
        const bool alias=def->tokens.front().kind==K::kw_using;if(alias&&resolve_only)fail("Alias templates do not have explicit specializations",F::unsupported);
        if(template_depth>=64)fail("Template instantiation depth exceeded",F::unsupported);++template_depth;struct depth_guard{unsigned& depth;~depth_guard(){--depth;}} guard{template_depth};
        const auto template_who=id;const bool single=!resolve_only&&def->parameters.size()==1;std::uint64_t single_argument=0;
        auto hit=[&](std::uint64_t arg){single_argument=arg;if(!single)return identity_ref{};const auto& e=template_hit_slot(template_who,arg);return e.definition==template_who&&e.argument==arg?e.specialization:identity_ref{};};
        auto remember=[&]{if(single)template_hit_slot(template_who,single_argument)={template_who,single_argument,id};};
        auto finish_hit=[&](identity_ref cached){template_close();id=cached;++model.template_requests;++model.template_hits;return named_type(id);};
        const auto template_id=def->tokens[1].identifier;std::string key(strings.get(template_id));key+='<';replay_frame frame;std::vector<std::int64_t> integers;
        advance();for(std::size_t i=0;i<def->parameters.size();++i){const auto& p=def->parameters[i];if(i){expect(K::comma,"Expected ',' between template arguments");key+=',';}if(p.type){auto t=parse_type(argument_scope);if(const auto cached=hit(t.type.value()))return finish_hit(cached);frame.bindings.emplace_back(p.name,t);if(!type_key(t.type,key))fail("Invalid template type argument");integers.push_back(0);}else{const auto n=expression();if(n<(std::numeric_limits<int>::min)()||n>(std::numeric_limits<int>::max)())fail("Template int argument is out of range");if(const auto cached=hit(static_cast<std::uint64_t>(n)))return finish_hit(cached);integers.push_back(n);key+=std::to_string(n);}if(key.size()>65536)fail("Template specialization name limit exceeded",F::unsupported);}
        template_close();key+='>';string_id name;require(strings.intern(key,name),"Template specialization name");id=resolve(def->scope,name,identity_kind::type,"Template specialization identity");if(resolve_only)return {};
        ++model.template_requests;if(types.find(id)||model.alias(id)){++model.template_hits;remember();return named_type(id);}
        if(const auto e=model.specializations.find(id.value());e!=model.specializations.end()){def=&e->second;frame.bindings.clear();integers.clear();}
        frame.definition=def;frame.template_name=template_id;frame.specialization=name;frame.integers=std::move(integers);
        // Same parser, local replay cursor. Restore the argument stream including
        // a pending second '>' of a shift_right token, even on failure.
        struct restore{parser& p;replay_frame* old;canonical_token tok;header_location last;number numeric;string_id literal;~restore(){p.replay=old;p.token=tok;p.last=last;p.replay_number=numeric;p.replay_literal=literal;}} saved{*this,replay,token,last,replay_number,replay_literal};
        auto execute=[&]{replay=&frame;token={};advance();++model.template_replays;if(alias)using_decl(def->scope);else {auto origin=def->index_origin;for(std::size_t i=0;def->index_parameter&&i<def->parameters.size();++i)if(def->parameters[i].name==def->index_parameter)origin=frame.integers[i];record(def->scope,0,def->index_member,origin);}if(!at(K::invalid))fail("Unexpected tokens after instantiated record",F::syntax);};
        if(source_phase)replay_source_definition(def->root,execute);else execute();
        remember();return named_type(id);
    }
    void template_decl(identity_ref owner){
        header_template_definition def;def.scope=owner;def.root=root_file;advance();expect(K::less,"Expected '<' after template");while(!at(K::greater)){header_template_parameter p;p.type=at(K::kw_typename)||at(K::kw_class);if(!p.type&&!at(K::kw_int))fail("Template parameters support typename/class and int",F::unsupported);advance();p.name=identifier("Expected template parameter name");if(std::any_of(def.parameters.begin(),def.parameters.end(),[&](auto x){return x.name==p.name;}))fail("Duplicate template parameter");if(def.parameters.size()>=32)fail("Template parameter limit exceeded",F::unsupported);def.parameters.push_back(p);advance();if(at(K::greater))break;expect(K::comma,"Expected ',' between template parameters");if(at(K::greater))fail("Trailing comma in template parameters",F::syntax);}
        const bool explicit_spec=def.parameters.empty();advance();const bool alias=at(K::kw_using);if((!alias&&!at(K::kw_struct)&&!at(K::kw_class))||(alias&&explicit_spec))fail("Expected a record or alias template",F::unsupported);
        auto save=[&]{if(def.tokens.size()>=1000000)fail("Template token limit exceeded",F::unsupported);def.tokens.push_back(capture());advance();};
        save();attributes(def.index_member,def.index_origin,&def.index_parameter);if(def.index_parameter&&std::none_of(def.parameters.begin(),def.parameters.end(),[&](auto p){return !p.type&&p.name==def.index_parameter;}))fail("cw::index requires an integer template parameter");const auto name=identifier("Expected template record name");if(std::any_of(def.parameters.begin(),def.parameters.end(),[&](auto p){return p.name==name;}))fail("Template record shadows its parameter");def.who=resolve(owner,name,identity_kind::type,"Template identity");if(types.find(def.who)||model.alias(def.who))fail("Template conflicts with a concrete type or alias");save();
        if(alias){while(!at(K::invalid)&&!at(K::semicolon))save();}else{if(explicit_spec){if(!at(K::less))fail("Expected arguments for explicit specialization",F::syntax);(void)instantiate(def.who,owner,true);}if(at(K::colon)){do{if(at(K::invalid)||at(K::semicolon))fail("Incomplete template base list",F::syntax);save();}while(!at(K::l_brace));}if(!at(K::l_brace))fail("Template requires a record body",F::unsupported);std::size_t braces=0;do{if(at(K::invalid))fail("Unterminated template record",F::syntax);if(at(K::kw_template))fail("Nested template declarations are unsupported",F::unsupported);if(at(K::l_brace))++braces;else if(at(K::r_brace))--braces;save();}while(braces);}
        if(!at(K::semicolon))fail("Expected ';' after template declaration",F::syntax);def.tokens.push_back(capture());auto& registry=explicit_spec?model.specializations:model.templates;
        if(const auto it=registry.find(def.who.value());it!=registry.end()){const auto& prev=it->second;if(prev.root==def.root)fail("Duplicate template definition in one Header root");bool same=prev.index_member==def.index_member&&prev.index_parameter==def.index_parameter&&prev.index_origin==def.index_origin&&prev.parameters.size()==def.parameters.size()&&prev.tokens.size()==def.tokens.size();for(std::size_t i=0;same&&i<prev.parameters.size();++i)same=prev.parameters[i].name==def.parameters[i].name&&prev.parameters[i].type==def.parameters[i].type;for(std::size_t i=0;same&&i<prev.tokens.size();++i){const auto& a=prev.tokens[i];const auto& b=def.tokens[i];same=a.kind==b.kind&&a.identifier==b.identifier&&a.numeric==b.numeric&&a.bits==b.bits&&(a.kind!=K::string_literal||a.literal==b.literal);}if(!same)fail("Conflicting template definitions across Header roots");advance();return;}
        if(explicit_spec&&types.find(def.who))fail("Explicit specialization follows instantiation");registry.emplace(def.who.value(),std::move(def));advance();
    }
    identity_ref visible(identity_ref from,string_id name,identity_kind k)const noexcept{header_sample_clock sample(profile?&profile->visible:nullptr);return ids.find_visible(from,name,k,profile?&profile->visible_probes:nullptr,profile?&profile->visible_index_probes:nullptr);}
    identity_ref resolve(identity_ref parent,string_id name,identity_kind k,std::string_view detail){identity_ref x;require(ids.resolve(parent,name,k,x),detail);return x;}
    void contribution(identity_ref id,header_location l,header_contribution_kind k){
        if(source_phase){model.contributions.push_source({id,root_file,l,k});return;}
        const auto index=model.contributions.size();
        model.contributions.push_back({id,root_file,l,k});
        if(!captures.empty()&&captures.back().eligible){
            if(index>=(std::numeric_limits<std::uint32_t>::max)())throw status_failure{server_status::io_error};
            captures.back().tape.push_back({{},static_cast<std::uint32_t>(index)});
        }
    }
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
    resolved_type parse_type(identity_ref owner){header_sample_clock sample(profile?&profile->parse_type:nullptr);bool c=false,v=false;qualifiers(c,v);resolved_type out;
        if(replay&&at(K::identifier)){for(const auto& b:replay->bindings)if(b.first==token.identifier){out=b.second;advance();return type_tail(out,c,v);}}
        if(builtin(kind())||(at(K::identifier)&&strings.get(token.identifier)=="__int64"))out.type=types.intrinsic(intrinsic());
        else {const auto name=identifier("Header Parser V2 expected a supported type");auto id=visible(owner,name,identity_kind::type);auto ns=id?identity_ref{}:visible(owner,name,identity_kind::namespace_scope);const auto where=loc();auto sc=id?I::none:scalar_name(strings.get(name));
            if(!id&&sc!=I::none){out.type=types.intrinsic(sc);advance();}
            else if(!id&&!ns&&strings.get(name)=="std"){advance();expect(K::scope,"Expected '::' after std");sc=at(K::identifier)?scalar_name(strings.get(token.identifier),true):I::none;if(sc==I::none)fail("Unsupported std scalar type name",F::unsupported);out.type=types.intrinsic(sc);advance();}
            else {if(!id&&!ns)unknown_type(owner,name);advance();if(id&&at(K::scope))ns=visible(owner,name,identity_kind::namespace_scope);while(take(K::scope)){const auto parent=ns?ns:id;if(!parent)fail("Unknown qualified type scope");const auto part=identifier("Expected qualified type name");id=ids.find(parent,part,identity_kind::type);ns=ids.find(parent,part,identity_kind::namespace_scope);advance();}if(!id)fail("Header Parser V2 named type is unknown");out=at(K::less)?instantiate(id,owner):named_type(id);contribution(id,where,header_contribution_kind::dependency);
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
    void arrays(resolved_type& t){const auto bracket=loc();std::array<std::uint64_t,4> inline_dimensions{};std::size_t count=0;std::vector<std::uint64_t> overflow;while(take(K::l_bracket)){const auto n=expression();if(n<=0)fail("Header Parser V2 array bound must be greater than zero");if(count<inline_dimensions.size())inline_dimensions[count]=static_cast<std::uint64_t>(n);else overflow.push_back(static_cast<std::uint64_t>(n));++count;expect(K::r_bracket,"Header Parser V2 expected ']' after array bound");}if(count&&t.is_reference)fail_at(bracket,"Header Parser V2 arrays of references are invalid");while(count){--count;const auto extent=count<inline_dimensions.size()?inline_dimensions[count]:overflow[count-inline_dimensions.size()];t.type=wrap(t.type,D::bounded_array,extent,"Header Parser V2 array declarator produces an invalid type");}}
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
    struct field_lookup {T type{};std::span<const semantic_step> path;bool accessible=true,invalid=false;};
    std::vector<semantic_step> constructor_walk_steps,constructor_result_steps;
    bool constructor_field_walk(identity_ref id,string_id name,unsigned depth,bool accessible,field_lookup& result){
        if(depth>=128)return false;
        const auto local=types.find_member(id,name);const auto fields=types.members(id);
        if(local!=prepared_types::no_member&&local<fields.size()){
            if(result.type)return false;
            constructor_result_steps.assign(constructor_walk_steps.begin(),constructor_walk_steps.end());
            constructor_result_steps.push_back({local,semantic_step_kind::member,{}});
            result.type=fields[local].type;result.accessible=accessible&&(depth==0||fields[local].access!=A::private_access);
            return true;
        }
        const auto parents=types.bases(id);
        for(std::size_t i=0;i<parents.size();++i){
            constructor_walk_steps.push_back({i,semantic_step_kind::base,{}});
            const bool valid=constructor_field_walk(parents[i].who,name,depth+1,accessible&&(depth==0||parents[i].access!=A::private_access),result);
            constructor_walk_steps.pop_back();if(!valid)return false;
        }
        return true;
    }
    field_lookup constructor_field(identity_ref id,string_id name){
        constructor_walk_steps.clear();constructor_result_steps.clear();field_lookup result;
        if(!constructor_field_walk(id,name,0,true,result))return {{},{},false,true};
        result.path=constructor_result_steps;return result;
    }
    bool scalar_leaf(T t)const noexcept {const auto* entry=types.find(type_who(t));return t.kind()==semantic_type_kind::intrinsic||(entry&&(entry->kind==semantic_named_kind::enumeration||entry->kind==semantic_named_kind::nominal_scalar));}
    bool aggregate_type(T t)const noexcept {const auto* n=types.find(type_who(t));const auto* d=types.derived(t);return (n&&n->kind==semantic_named_kind::record)||(d&&d->kind==D::bounded_array);}
    string_id intern(std::string_view text){string_id id;require(strings.intern(text,id),"Header string identity");return id;}
    std::string_view spelling()const noexcept{return replay?strings.get(replay_literal):token.source.spelling;}
    std::span<const std::uint8_t> string_bytes(T target){
        const auto* array=types.derived(target);const bool is_array=array&&array->kind==D::bounded_array&&array->child==types.intrinsic(I::char_type);const auto bound=is_array?array->extent:0;
        if(!is_array&&!const_char_pointer(types,target))fail("String initializer requires a bounded char array or pointer to const char");
        // Borrowed only until the current initializer/assignment is emitted.
        auto& bytes=string_buffer;bytes.clear();
        while(at(K::string_literal)){const auto text=spelling();if(text.size()<2||text.front()!='"'||text.back()!='"')fail("Only ordinary narrow string literals are supported",F::unsupported);
            for(std::size_t i=1;i+1<text.size();++i){unsigned value=static_cast<unsigned char>(text[i]);if(text[i]=='\\'){
                if(++i+1>=text.size())fail("Incomplete string escape",F::syntax);
                switch(text[i]){case 'n':value=10;break;case 'r':value=13;break;case 't':value=9;break;case 'a':value=7;break;case 'b':value=8;break;case 'f':value=12;break;case 'v':value=11;break;
                    case '\\':value='\\';break;case '"':value='"';break;case '\'':value='\'';break;case '?':value='?';break;
                    default:{const bool hex=text[i]=='x';const auto start=hex?i+1:i;auto end=start;while(end+1<text.size()&&(hex?((text[end]>='0'&&text[end]<='9')||(text[end]>='a'&&text[end]<='f')||(text[end]>='A'&&text[end]<='F')):(end<start+3&&text[end]>='0'&&text[end]<='7')))++end;
                        if(start==end)fail("Unsupported string escape",F::unsupported);unsigned code=0;const auto result=std::from_chars(text.data()+start,text.data()+end,code,hex?16:8);if(result.ec!=std::errc{}||code>255)fail("String escape exceeds narrow character range");value=code;i=end-1;break;}}
                }bytes.push_back(static_cast<std::uint8_t>(value));if(is_array&&bytes.size()>=bound)fail("String initializer including NUL exceeds char array bound");}
            advance();
        }bytes.push_back(0);return bytes;
    }
    void initialize_bytes(identity_ref id,T type,std::span<const std::uint8_t> bytes){
        for(std::size_t i=0;i<bytes.size();++i){if(!bytes[i])continue;const semantic_step step{i,semantic_step_kind::array_index,{}};std::uint32_t path=0;require(model.objects.intern_resolved_path(type,std::span{&step,1},types.intrinsic(I::char_type),path),"String backing path");bool replaced=false;require(model.objects.initialize({id,semantic_endpoint_ref::path(path)},char_value(bytes[i]),replaced),"String backing initialization");}
    }
    void parse_string(T target,operand& o){
        o.bytes=string_bytes(target);if(!const_char_pointer(types,target))return;
        const auto content=intern(std::string_view(reinterpret_cast<const char*>(o.bytes.data()),o.bytes.size()));const auto scope_name=intern("<string-literals>");const auto object_name=intern("<literal:"+std::to_string(content.value())+">");
        const auto scope=resolve(ids.root(),scope_name,identity_kind::namespace_scope,"Literal scope");const auto id=resolve(scope,object_name,identity_kind::object,"Literal object");
        if(!model.objects.find_object(id)){const auto type=wrap(types.intrinsic(I::char_type),D::bounded_array,o.bytes.size(),"String backing array");std::uint32_t slot=0;require(model.objects.add_object(id,type,semantic_objects::internal_static,{},slot),"String backing object");initialize_bytes(id,type,o.bytes);}
        o.value={0,0,id.value(),V::object_binding};o.bytes={};contribution(id,o.location,header_contribution_kind::object);contribution(id,o.location,header_contribution_kind::dependency);
    }
    selector_range relative_path(string_id first={}){
        const auto start=selectors.size();if(!first&&take(K::kw_this))expect(K::arrow,"Expected '->' after 'this' in aggregate reference");
        for(;;){if(first){selectors.push_back({first,0});first={};}else{const auto name=identifier("Expected relative member path in Header reference");selectors.push_back({name,0});advance();}
            while(take(K::l_bracket)){const bool negative=take(K::minus);const auto n=current_number();if(!n.valid||n.real)fail("Expected constant array index in Header reference",F::syntax);const auto limit=std::uint64_t{1}<<63;selectors.push_back({{},negative?std::uint64_t{0}-n.bits:n.bits,negative?n.bits>limit:n.bits>=limit});advance();expect(K::r_bracket,"Expected ']' in Header reference");}
            if(!take(K::dot))break;
        }
        if(selectors.size()>(std::numeric_limits<std::uint32_t>::max)())throw status_failure{server_status::io_error};note_selector_peak();return {static_cast<std::uint32_t>(start),static_cast<std::uint32_t>(selectors.size()-start)};
    }
    selector_range target_selectors(string_id root,std::span<const named_step> steps={}){
        const named_step first{root,0};auto r=append_selectors(selectors,std::span<const named_step>{&first,1});r.count+=append_selectors(selectors,steps).count;note_selector_peak();return r;
    }
    identity_ref relative_static(identity_ref owner,selector_range r) const noexcept {
        const auto steps=select(selectors,r);return steps.size()==1&&steps[0].name?static_object(owner,steps[0].name):identity_ref{};
    }
    // Source endpoint lookup is distinct from constructor member lookup.
    T without_cv(T type) const noexcept {while(const auto* d=types.derived(type)){if(!cv(d->kind))break;type=d->child;}return type;}
    T selector_type(T type,std::vector<semantic_step>& steps){type=without_cv(type);if(const auto* d=types.derived(type);d&&reference(d->kind)){steps.push_back({0,semantic_step_kind::dereference,{}});type=without_cv(d->child);}return type;}
    struct member_transition {std::uint64_t key=0;T type{};std::uint8_t count=0;std::array<semantic_step,8> path{};};
    std::vector<member_transition> member_transitions=std::vector<member_transition>(2048);
    bool source_member(identity_ref owner,string_id name,std::vector<semantic_step>& steps,T& type){
        const auto key=(std::uint64_t{owner.value()}<<32)|name.value();
        auto h=key;h^=h>>33;h*=0xff51afd7ed558ccdULL;h^=h>>33;
        auto& e=member_transitions[static_cast<std::size_t>(h)&(member_transitions.size()-1)];
        if(key&&e.key==key){if(!e.count)return false;steps.insert(steps.end(),e.path.begin(),e.path.begin()+e.count);type=e.type;return true;}
        const auto begin=steps.size();const auto* record=types.find(owner);
        const bool stable=record&&record->defined&&record->kind==semantic_named_kind::record;
        const bool found=source_member_walk(owner,name,steps,type,0);
        const auto count=steps.size()-begin;
        if(stable&&key&&count<=e.path.size()){
            e.key=key;e.count=found?static_cast<std::uint8_t>(count):0;e.type=found?type:T{};
            if(found)std::copy_n(steps.begin()+static_cast<std::ptrdiff_t>(begin),count,e.path.begin());
        }
        return found;
    }
    bool source_member_walk(identity_ref owner,string_id name,std::vector<semantic_step>& steps,T& type,unsigned depth){
        if(depth>=64) return false;
        const auto* record=types.find(owner);if(!record||!record->defined||record->kind!=semantic_named_kind::record)return false;
        std::uint32_t local=prepared_types::no_member;
        if(const auto* field=types.lookup_member(*record,name,local)){steps.push_back({local,semantic_step_kind::member,{}});type=field->type;return true;}
        const auto bases=types.bases(*record);for(std::size_t i=0;i<bases.size();++i){const auto begin=steps.size();steps.push_back({i,semantic_step_kind::base,{}});if(source_member_walk(bases[i].who,name,steps,type,depth+1))return true;steps.resize(begin);}return false;
    }
    bool indexed_field(identity_ref owner,std::vector<semantic_step>& ancestry,std::vector<semantic_step>& selected,T& type,std::int64_t& origin,unsigned depth=0){
        const auto* entry=types.find(owner);if(!entry||entry->kind!=semantic_named_kind::record)return false;
        if(entry->index_member){if(type)return false;const auto fields=types.members(owner);const auto member=entry->index_member-1u;if(member>=fields.size())return false;const auto& field=fields[member];const auto bits=std::uint32_t(field.origin[0])|(std::uint32_t(field.origin[1])<<8)|(std::uint32_t(field.origin[2])<<16);origin=(bits&0x800000u)?static_cast<std::int64_t>(bits)-0x1000000:bits;selected=ancestry;selected.push_back({member,semantic_step_kind::member,{}});type=field.type;return true;}
        const auto bases=types.bases(owner);if(depth>=64)return bases.empty();for(std::size_t i=0;i<bases.size();++i){ancestry.push_back({i,semantic_step_kind::base,{}});const bool valid=indexed_field(bases[i].who,ancestry,selected,type,origin,depth+1);ancestry.pop_back();if(!valid)return false;}return true;
    }
    // Single semantic traversal. No textual path, no second resolve_path walk.
    bool resolve_relative(T root,std::span<const named_step> path,std::vector<semantic_step>& steps,T& type){
        steps.clear();type=root;if(!types.contains(root)||path.empty())return false;
        for(const auto& part:path){
            if(steps.size()>=128||part.invalid)return false;
            type=selector_type(type,steps);
            if(!part.name){const auto logical=std::bit_cast<std::int64_t>(part.index);
                std::int64_t origin=0;const auto* array=types.derived(type);if(!array||array->kind!=D::bounded_array){index_ancestry.clear();index_selected.clear();T field;if(!indexed_field(type_who(type),index_ancestry,index_selected,field,origin)||!field)return false;steps.insert(steps.end(),index_selected.begin(),index_selected.end());type=selector_type(field,steps);array=types.derived(type);}
                if(!array||array->kind!=D::bounded_array||logical<origin)return false;const auto index=static_cast<std::uint64_t>(logical)-static_cast<std::uint64_t>(origin);if(index>=array->extent)return false;steps.push_back({index,semantic_step_kind::array_index,{}});type=array->child;
            }else if(!source_member(type_who(type),part.name,steps,type))return false;
            if(steps.size()>128)return false;
        }return types.contains(type);
    }
    bool binding_compatible(T target,T source,bool address) const noexcept {
        if(const auto* d=types.derived(source);d&&reference(d->kind))source=d->child;
        bool tc=false,tv=false,sc=false,sv=false;
        while(const auto* d=types.derived(target)){if(!cv(d->kind))break;tc|=d->kind==D::const_qualified;tv|=d->kind==D::volatile_qualified;target=d->child;}
        while(const auto* d=types.derived(source)){if(!cv(d->kind))break;sc|=d->kind==D::const_qualified;sv|=d->kind==D::volatile_qualified;source=d->child;}
        return (!sc||tc)&&(!sv||tv)&&(target==source||(address&&target==types.intrinsic(I::void_type)));
    }
    bool public_base_path(T from,T to,std::vector<semantic_step>& selected){
        const auto target=type_who(without_cv(to));const auto source=type_who(from);if(!target||!source)return false;
        std::vector<semantic_step> path;unsigned matches=0;
        const auto walk=[&](auto&& self,identity_ref current,bool accessible,unsigned depth)->void{if(!current||depth>=128||matches>1)return;if(current==target){++matches;if(accessible)selected=path;return;}const auto bases=types.bases(current);for(std::size_t i=0;i<bases.size();++i){path.push_back({i,semantic_step_kind::base,{}});self(self,bases[i].who,accessible&&bases[i].access==A::public_access,depth+1);path.pop_back();}};
        walk(walk,source,true,0);return matches==1&&!selected.empty();
    }
    // Complete rules at record commit. Failed/forward candidates retain only
    // their compact selectors until the V4 Header binding diagnostic boundary.
    // No published model can contain a pending rule.
    const char* resolve_binding(identity_ref owner,const binding_draft& draft,const std::vector<named_step>& arena,const std::vector<semantic_step>& prepared,header_binding_rule& result){
        const auto root=types.named(owner);T target,source;auto source_root=root;auto external=draft.static_referent;
        std::span<const semantic_step> target_path;
        if(draft.target_type){target=draft.target_type;target_path=select(prepared,draft.target);if(target_path.size()>128)return "Invalid target path in Header aggregate reference";}
        else {if(!resolve_relative(root,select(arena,draft.target),target_steps,target))return "Invalid target path in Header aggregate reference";target_path=target_steps;}
        if(resolve_relative(root,select(arena,draft.referent),referent_steps,source))external={};
        else {const auto* object=model.objects.object(model.objects.find_object(external));if(!object)return "Unknown referent in Header aggregate reference";source_root=source=object->type;referent_steps.clear();}
        const auto* d=types.derived(target);if(!d||(draft.address?d->kind!=D::pointer:!reference(d->kind)))return "Header binding requires a reference or an explicit pointer target";
        auto source_type=source;if(const auto* ref=types.derived(source_type);ref&&reference(ref->kind))source_type=ref->child;
        if(!binding_compatible(d->child,source_type,draft.address)){
            base_steps.clear();if(!public_base_path(source_type,d->child,base_steps))return "Header aggregate reference types differ";
            if(source_type!=source)referent_steps.push_back({0,semantic_step_kind::dereference,{}});
            referent_steps.insert(referent_steps.end(),base_steps.begin(),base_steps.end());if(referent_steps.size()>128)return "Header aggregate reference types differ";
            source=without_cv(d->child);
        }
        require(model.objects.program_endpoint(root,target_path,target,result.target_path),"Relative target emission");
        require(model.objects.program_endpoint(source_root,referent_steps,source,result.referent_path),"Relative referent emission");
        model.binding_resolved_paths+=2;result.static_referent=external;result.address=draft.address;return nullptr;
    }
    void publish_bindings(identity_ref owner,const std::vector<binding_draft>& rules){
        if(rules.empty())return;phase_clock clock(profile?&profile->binding_commit_ns:nullptr);auto& program=model.binding_programs[owner.value()];auto& locations=model.binding_locations[owner.value()];
        for(const auto& draft:rules){header_binding_rule rule;if(draft.target_type)++model.binding_prepared_targets;
            if(resolve_binding(owner,draft,selectors,typed_targets,rule)){
                auto pending=draft;if(draft.target_type)pending.target=append_selectors(pending_typed_targets,select(typed_targets,draft.target));else pending.target=append_selectors(pending_selectors,select(selectors,draft.target));pending.referent=append_selectors(pending_selectors,select(selectors,draft.referent));
                pending_bindings.push_back({owner,program.size(),pending});++model.binding_deferred;note_selector_peak();
            }else ++model.binding_direct;
            program.push_back(rule);locations.push_back(draft.location);
        }
    }
    void resolve_pending_bindings(){
        // Only rare pending entries, in original emission order. Preserve
        // diagnostic precedence against later Header declaration errors.
        for(const auto& p:pending_bindings){auto& rule=model.binding_programs.at(p.owner.value())[p.index];if(const auto* error=resolve_binding(p.owner,p.draft,pending_selectors,pending_typed_targets,rule))fail_at(p.draft.location,error);}
    }
    std::string who_text(identity_ref id) const {if(!id||id==ids.root())return {};identity_record entry;if(!ids.record(id,entry))return "<invalid WHO>";return who_text(entry.parent)+"/"+std::string(strings.get(entry.name));}
    std::string type_text(T type,unsigned depth=0) const {if(depth>=128)return "<depth limit>";if(type.kind()==semantic_type_kind::named)return who_text(type_who(type));if(const auto* d=types.derived(type))return "derived("+std::to_string(static_cast<unsigned>(d->kind))+","+std::to_string(d->extent)+","+type_text(d->child,depth+1)+")";return "intrinsic("+std::to_string(type.payload())+")";}
    void report_conflict(identity_ref id,R kind,const std::vector<semantic_member>& members,const std::vector<semantic_value>& values,const std::vector<semantic_base>& bases,bool polymorphic,std::uint16_t index,header_location location){
        if(!conflict_report)return;std::ostringstream out;out<<"TYPE_DEFINITION_CONFLICT\ntype="<<who_text(id)<<"\nwho="<<id.value()<<"\nfile_id="<<location.file.value()<<" offset="<<location.range.offset<<" length="<<location.range.length<<'\n';
        if(const auto* file=config.find(location.file)){const auto path=file->path.u8string();out<<"file="<<std::string(path.begin(),path.end())<<'\n';const auto bytes=config.snapshot(location.file);const auto offset=std::min<std::size_t>(location.range.offset,bytes.size());out<<"line="<<1+std::count(bytes.begin(),bytes.begin()+static_cast<std::ptrdiff_t>(offset),'\n')<<'\n';}
        const auto* previous=types.find(id);const auto old_m=types.members(id);const auto old_b=types.bases(id);for(const auto& base:bases){const auto* p=types.find(base.who);polymorphic|=p&&p->polymorphic;}
        out<<"candidate kind="<<static_cast<unsigned>(kind)<<" polymorphic="<<polymorphic<<" index="<<index<<" members="<<members.size()<<" bases="<<bases.size()<<'\n';
        if(previous)out<<"previous defined="<<previous->defined<<" kind="<<static_cast<unsigned>(previous->record_kind)<<" polymorphic="<<previous->polymorphic<<" index="<<previous->index_member<<" members="<<old_m.size()<<" bases="<<old_b.size()<<'\n';
        auto value=[&](semantic_value v){out<<"kind="<<static_cast<unsigned>(v.kind)<<" bits="<<v.bits()<<" operand="<<v.operand;if(v.kind==V::object_binding)out<<" object="<<who_text(identity_ref::from_raw(v.operand));};
        if(!previous)out<<"reason=missing declaration\n";else if(previous->defined){if(previous->record_kind!=kind||previous->polymorphic!=polymorphic||previous->index_member!=index||old_m.size()!=members.size()||old_b.size()!=bases.size())out<<"reason=record shape mismatch\n";
            for(std::size_t i=0;i<std::min(old_b.size(),bases.size());++i)if(old_b[i].who!=bases[i].who||old_b[i].access!=bases[i].access||old_b[i].flags!=bases[i].flags)out<<"reason=base mismatch index="<<i<<" previous="<<who_text(old_b[i].who)<<" candidate="<<who_text(bases[i].who)<<'\n';}
        for(std::size_t i=0;i<members.size();++i){const auto& field=members[i];if(!types.contains(field.type))out<<"reason=unregistered member type index="<<i<<" member="<<strings.get(field.name)<<" type="<<type_text(field.type)<<'\n';if(previous&&previous->defined&&i<old_m.size()){const auto& old=old_m[i];const auto old_value=types.construction(id,static_cast<std::uint32_t>(i));const auto new_value=values[i];if(old.name!=field.name||old.type!=field.type||old.access!=field.access||old_value!=new_value||!std::equal(std::begin(old.origin),std::end(old.origin),std::begin(field.origin))){out<<"reason=member mismatch index="<<i<<" member="<<strings.get(field.name)<<" previous_name="<<strings.get(old.name)<<"\nprevious_type="<<type_text(old.type)<<" raw="<<old.type.value()<<" access="<<static_cast<unsigned>(old.access)<<" origin="<<unsigned(old.origin[0])<<','<<unsigned(old.origin[1])<<','<<unsigned(old.origin[2])<<"\ncandidate_type="<<type_text(field.type)<<" raw="<<field.type.value()<<" access="<<static_cast<unsigned>(field.access)<<" origin="<<unsigned(field.origin[0])<<','<<unsigned(field.origin[1])<<','<<unsigned(field.origin[2])<<"\nprevious_default ";value(old_value);out<<"\ncandidate_default ";value(new_value);out<<'\n';}}}
        for(std::size_t i=0;i<members.size();++i){out<<"candidate_field["<<i<<"] "<<strings.get(members[i].name)<<" "<<type_text(members[i].type)<<" ";value(values[i]);out<<'\n';}
        *conflict_report=out.str();
    }
    void aggregate(identity_ref owner,T target,operand& op,std::vector<aggregate_value>& out,std::vector<semantic_step>& out_steps,std::vector<binding_draft>& bindings,std::vector<semantic_step>& target_path,bool accessible=true,unsigned depth=0){
        const auto id=type_who(target);const auto* n=types.find(id);const auto* d=types.derived(target);
        const bool rec=n&&n->kind==semantic_named_kind::record;const bool arr=d&&d->kind==D::bounded_array;const bool designated=at(K::dot);
        auto fields=types.members(id);const auto extent=arr?d->extent:0;const auto element=arr?d->child:T{};bool indexed_base=false;
        if(rec&&!designated&&fields.empty()){const auto bases=types.bases(id);if(bases.size()==1){const auto* parent=types.find(bases[0].who);if(parent&&parent->index_member==1&&types.bases(parent->who).empty()&&types.members(parent->who).size()==1){fields=types.members(parent->who);indexed_base=true;}}}
        if((!rec&&!arr)||(designated&&!rec)||(rec&&!designated&&!types.bases(id).empty()&&!indexed_base&&!(n->index_member==1&&fields.size()==1)))fail("Unsupported target for aggregate member initializer",F::unsupported);
        std::uint64_t next=0;
        while(!at(K::r_brace)){
            T child;const auto target_mark=target_path.size();bool child_accessible=accessible;
            if(rec){if(designated){expect(K::dot,"Expected a field designator");const auto name=identifier("Expected a field name after '.'");const auto i=types.find_member(id,name);if(i==prepared_types::no_member||i>=fields.size())fail("Unknown aggregate initializer field");if(i<next)fail("Aggregate designators must follow field declaration order");next=static_cast<std::uint64_t>(i)+1;child=fields[i].type;target_path.push_back({i,semantic_step_kind::member,{}});advance();expect(K::assign,"Expected '=' after field designator");}else{if(next>=fields.size())fail("Too many record initializers");const auto index=next++;const auto& field=fields[static_cast<std::size_t>(index)];child=field.type;if(indexed_base){target_path.push_back({0,semantic_step_kind::base,{}});child_accessible&=field.access!=A::private_access;}target_path.push_back({index,semantic_step_kind::member,{}});}}
            else{if(next>=extent)fail("Too many array initializers");const auto index=next++;child=element;target_path.push_back({index,semantic_step_kind::array_index,{}});}
            if(depth>=256)fail("Aggregate initializer path exceeds supported depth",F::unsupported);
            if(take(K::l_brace)){if(!take(K::r_brace))aggregate(owner,child,op,out,out_steps,bindings,target_path,child_accessible,depth+1);}
            else{const auto* shape=types.derived(child);if(shape&&reference(shape->kind))op.relative=relative_path();else if(shape&&shape->kind==D::pointer&&take(K::ampersand)){op.address=true;op.relative=relative_path();}else op.value=scalar(owner,op.enum_owner);
                if(op.relative){bindings.push_back({append_selectors(typed_targets,std::span<const semantic_step>{target_path}),op.relative,relative_static(owner,op.relative),op.location,op.address,child});note_selector_peak();}
                else out.push_back({append_selectors(out_steps,std::span<const semantic_step>{target_path}),op.value,child,op.enum_owner,child_accessible});
                op.enum_owner={};op.relative={};op.address=false;}
            target_path.resize(target_mark);if(!take(K::comma))break;
        }expect(K::r_brace,"Expected '}' after aggregate member initializer");
    }
    // Opaque parameterized overloads do not supply automatic defaults in V4.
    void balanced(unsigned depth=0){if(depth>=256)fail("Function delimiter nesting exceeds supported depth",F::unsupported);const auto close=at(K::l_paren)?K::r_paren:at(K::l_bracket)?K::r_bracket:K::r_brace;advance();while(!at(close)){if(at(K::invalid))fail("Function declaration or body is not closed",F::syntax);if(at(K::r_paren)||at(K::r_bracket)||at(K::r_brace))fail("Mismatched function delimiter",F::syntax);if(at(K::l_paren)||at(K::l_bracket)||at(K::l_brace))balanced(depth+1);else advance();}advance();}
    void method_tail(bool virtual_prefix,bool base_polymorphic,bool& declares_virtual,bool conversion=false,bool assignment=false,bool subscript=false,bool binary=false,bool increment=false){
        if(!at(K::l_paren))fail("Expected '(' after method declarator",F::syntax);
        unsigned depth=0;bool conversion_void=false,sole_void=false,postfix_parameter=false,postfix_name=false;std::size_t parameter_tokens=0;
        do{if(at(K::invalid))fail("Method parameter list is not closed",F::syntax);
            if((assignment||subscript||binary)&&depth==1&&!at(K::r_paren)){if(at(K::comma)||at(K::ellipsis)||at(K::assign))fail("Named operator requires one parameter without a default argument",F::syntax);sole_void=parameter_tokens==0&&at(K::kw_void);++parameter_tokens;}
            if(increment&&depth==1&&!at(K::r_paren)){if(!postfix_parameter&&at(K::kw_int))postfix_parameter=true;else if(postfix_parameter&&!postfix_name&&at(K::identifier))postfix_name=true;else fail("Increment/decrement operator requires no parameter or a single int parameter",F::syntax);}
            if(conversion&&depth&&!at(K::r_paren)){if(!conversion_void&&at(K::kw_void))conversion_void=true;else fail("This operator must have an empty parameter list",F::syntax);}
            if(at(K::l_paren))++depth;else if(at(K::r_paren))--depth;advance();
        }while(depth);
        if((assignment||subscript||binary)&&(!parameter_tokens||sole_void))fail("Named operator requires one parameter",F::syntax);
        bool override_seen=false,final_seen=false,ref_seen=false;
        for(;;){if((conversion||assignment||subscript||binary)&&!ref_seen&&(at(K::ampersand)||at(K::logical_and))){ref_seen=true;advance();continue;}
            if(at(K::kw_const)||at(K::kw_volatile)){advance();continue;}
            if(take(K::kw_noexcept)){if(at(K::l_paren)){unsigned nesting=0;do{if(at(K::invalid))fail("noexcept expression is not closed",F::syntax);if(at(K::l_paren))++nesting;else if(at(K::r_paren))--nesting;advance();}while(nesting);}continue;}
            if(!override_seen&&word("override")){override_seen=true;advance();continue;}if(!final_seen&&word("final")){final_seen=true;advance();continue;}break;}
        bool pure=false,special=false;if(take(K::assign)){special=true;const auto n=current_number();if(n.valid&&!n.real&&!n.bits)pure=true;else if((conversion||subscript||binary||!at(K::kw_default))&&!at(K::kw_delete))fail("Method declaration supports only '= 0', '= default', or '= delete'",F::unsupported);advance();}
        if((override_seen||final_seen||pure)&&!virtual_prefix&&!base_polymorphic)fail("override/final/pure method requires a polymorphic base or explicit virtual");
        declares_virtual|=virtual_prefix||override_seen||final_seen||pure;
        if(at(K::l_brace)){if(special)fail("Special method declaration must end with ';'",F::syntax);balanced();return;}
        if(!take(K::semicolon))fail("Expected method body or ';'",F::unsupported);
    }
    void named_operator(string_id record_name,bool v,bool base,bool& declared){
        if(at(K::identifier)){if(token.identifier!=record_name)fail("In-class operator qualifier must name the enclosing record");advance();expect(K::scope,"In-class operator qualification is supported only for the enclosing record");}
        expect(K::kw_operator,"In-class qualification is supported only for named operators");
        if(at(K::plus_plus)||at(K::minus_minus)){advance();method_tail(v,base,declared,false,false,false,false,true);return;}
        if(take(K::l_bracket)){expect(K::r_bracket,"Expected ']' in operator[] declarator");method_tail(v,base,declared,false,false,true);return;}
        bool assignment=at(K::assign),conversion=at(K::exclamation),binary=false;
        if(!assignment&&!conversion){switch(kind()){case K::plus_assign:case K::minus_assign:case K::star_assign:case K::slash_assign:case K::percent_assign:case K::caret_assign:case K::ampersand_assign:case K::pipe_assign:case K::shift_left_assign:case K::shift_right_assign:case K::equal:case K::not_equal:case K::less:case K::greater:case K::less_equal:case K::greater_equal:binary=true;break;default:fail("Named operator declarator is not supported",F::unsupported);}}
        advance();method_tail(v,base,declared,conversion,assignment,false,binary);
    }
    operand ctor_operand(identity_ref owner,header_location l,const record_name_index& names){operand o;o.location=l;o.explicit_value=true;bool ref_name=false;if(at(K::identifier)){identity_ref e;semantic_value v;ref_name=names.contains(token.identifier.value())||(!types.enum_constant(owner,token.identifier,false,e,v)&&!visible(owner,token.identifier,identity_kind::type)&&!visible(owner,token.identifier,identity_kind::namespace_scope));}
        if(ref_name||at(K::kw_this)){if(take(K::kw_this))expect(K::dot,"Expected '.' after this in reference binding");o.reference_at=loc();o.reference=identifier("Reference initializer must name another member");advance();}else o.value=scalar(owner,o.enum_owner);return o;}
    template<class Direct,class Nested,class StringTarget,class StringEmit>
    void constructor(identity_ref owner,bool& seen,const record_name_index& names,Direct direct,Nested nested,StringTarget string_target,StringEmit string_emit){header_sample_clock sample(profile?&profile->constructor:nullptr);
        expect(K::l_paren,"Header Parser V2 expected '(' after constructor name");bool parameterized=!at(K::r_paren),parameter_token=false;
        if(take(K::kw_void)){if(at(K::comma))fail("void must be the only constructor parameter",F::syntax);parameterized=!at(K::r_paren);parameter_token=parameterized;}
        while(!at(K::r_paren)){if(at(K::invalid)||at(K::semicolon)||at(K::r_brace)||at(K::r_bracket))fail("Constructor parameter list is not closed",F::syntax);if(take(K::comma)){if(!parameter_token)fail("Expected constructor parameter",F::syntax);parameter_token=false;}else{parameter_token=true;if(at(K::l_paren)||at(K::l_bracket)||at(K::l_brace))balanced();else advance();}}
        if(parameterized&&!parameter_token)fail("Expected constructor parameter after comma",F::syntax);if(!parameterized){if(seen)fail("Header Parser V2 supports one managed default constructor per record");seen=true;}advance();if(take(K::kw_noexcept)&&at(K::l_paren))balanced();
        if(take(K::semicolon))return;
        if(take(K::assign)){if(parameterized){if(!at(K::kw_default)&&!at(K::kw_delete))fail("Constructor declaration requires '= default' or '= delete'",F::syntax);advance();expect(K::semicolon,"Expected ';' after constructor declaration");}else{expect(K::kw_default,"Header Parser V2 managed constructor supports '= default' only");expect(K::semicolon,"Header Parser V2 expected ';' after '= default'");}return;}
        if(parameterized){if(take(K::colon)){for(;;){identifier("Expected constructor initializer name");advance();while(take(K::scope)){identifier("Expected qualified constructor initializer name");advance();}if(!at(K::l_paren)&&!at(K::l_brace))fail("Expected constructor initializer arguments",F::syntax);balanced();if(!take(K::comma))break;}}if(!at(K::l_brace))fail("Expected constructor body or declaration terminator",F::syntax);balanced();return;}
        if(take(K::colon)){for(;;){const auto l=loc();const auto name=identifier("Header Parser V2 expected constructor member name");advance();if(!at(K::l_paren)&&!at(K::l_brace))fail("Header Parser V2 expected constructor member initializer",F::syntax);const auto close=at(K::l_paren)?K::r_paren:K::r_brace;advance();operand o;o.location=l;if(!at(close))o=ctor_operand(owner,l,names);o.member_initializer=true;expect(close,"Header Parser V2 expected end of constructor member initializer");direct(name,o);if(!take(K::comma))break;}}
        expect(K::l_brace,"Header Parser V2 expected managed constructor body");nested_operand item;while(!at(K::r_brace)){if(at(K::invalid))fail("Header Parser V2 managed constructor body is not closed",F::syntax);if(!at(K::identifier))fail("Header Parser V2 constructor body supports direct field assignments only",F::unsupported);item.path.clear();item.op={};const auto l=loc();item.root=token.identifier;advance();while(at(K::dot)||at(K::l_bracket)){if(item.path.size()>=256)fail("Constructor path exceeds supported depth",F::unsupported);if(take(K::dot)){const auto name=identifier("Invalid nested constructor field path");item.path.push_back({name,0});advance();}else{advance();const bool neg=take(K::minus);const auto n=current_number();if(!n.valid||n.real)fail("Constructor array index requires a decimal integer literal",F::unsupported);item.path.push_back({{},neg?std::uint64_t{0}-n.bits:n.bits});advance();expect(K::r_bracket,"Expected ']' after constructor array index");}}
            expect(K::assign,"Header Parser V2 expected '=' in constructor field assignment");item.op.location=l;
            if(item.path.empty()&&take(K::ampersand)){item.op.address=true;item.op.relative=relative_path();expect(K::semicolon,"Expected ';' after constructor address binding");nested(item);continue;}
            if(!item.path.empty()&&at(K::string_literal)){const auto target=string_target(item);const auto bytes=string_bytes(target);expect(K::semicolon,"Expected ';' after constructor string assignment");string_emit(bytes,target);continue;}
            if(!item.path.empty()&&at(K::kw_this))item.op.relative=relative_path();else{item.op=ctor_operand(owner,l,names);if(!item.path.empty()&&item.op.reference){item.op.relative=relative_path(item.op.reference);item.op.reference={};}}
            item.op.body_assignment=true;expect(K::semicolon,"Header Parser V2 expected ';' after constructor field assignment");if(item.path.empty())direct(item.root,item.op);else nested(item);
        }advance();
    }
    std::uint64_t construction_shape_key(const std::vector<resolved_override>& overrides,const std::vector<semantic_step>& steps) const noexcept {
        std::uint64_t h=overrides.size();
        for(const auto i:{std::size_t{0},overrides.size()/2,overrides.size()-1}){
            const auto& item=overrides[i];const auto path=select(steps,item.steps);
            h^=model.objects.selector_hash(path)+0x9e3779b97f4a7c15ull+(h<<6)+(h>>2);
            h^=std::uint64_t{item.leaf.value()}*0xbf58476d1ce4e5b9ull+static_cast<unsigned>(item.value.kind)+(h<<6)+(h>>2);
            if(item.value.kind==V::byte_array)h^=std::uint64_t{item.value.operand}*0x94d049bb133111ebull;
        }
        return h;
    }
    bool same_construction_shape(std::span<const header_path_instruction> shape,const std::vector<resolved_override>& overrides,const std::vector<semantic_step>& steps) const noexcept {
        if(shape.size()!=overrides.size())return false;
        for(std::size_t i=0;i<shape.size();++i){const auto& op=shape[i];const auto& item=overrides[i];const auto* path=model.objects.path(op.path);
            if(!path||path->value!=item.leaf||op.value.kind!=item.value.kind||
               (item.value.kind==V::byte_array&&op.value.operand!=item.value.operand)||!model.objects.path_matches(op.path,select(steps,item.steps)))return false;}
        return true;
    }
    semantic_value commit_construction_value(semantic_value value,const std::vector<std::uint8_t>& bytes){
        if(value.kind==V::byte_array){const auto data=std::span<const std::uint8_t>{bytes}.subspan(value.low,value.operand);
            if(data.size()>(std::numeric_limits<std::uint32_t>::max)()-model.construction_bytes.size())throw status_failure{server_status::io_error};
            value.low=static_cast<std::uint32_t>(model.construction_bytes.size());model.construction_bytes.insert(model.construction_bytes.end(),data.begin(),data.end());
            ++model.bulk_runs;model.bulk_values+=data.size();}
        return value;
    }
    void publish_path_program(identity_ref owner,std::vector<resolved_override>& overrides,std::vector<semantic_step>& override_steps,const std::vector<std::uint8_t>& bytes){
        if(overrides.empty())return;phase_clock clock(profile?&profile->override_commit_ns:nullptr);
        // Exact owner-local last-wins lookup. Only constructor overrides need
        // this equality; binding occurrences retain their ordered semantics.
        // No global path index and no new path for an existing override.
        auto& prior=model.path_programs[owner.value()];
        // Bulk ranges are disjoint unless their typed array prefix coincides.
        // A hash collision conservatively selects the legacy scalar path; it
        // can never cause an incorrect merge. Repeated definitions require the
        // legacy per-leaf conflict check (including partially touched ranges).
        // Only an empty owner program can take this path. The matched source
        // is already a normalized, unique, nonoverlapping ordered program.
        // Incoming operations have already been type-checked by this parser.
        // Exact sequence equality proves no last-wins or bulk expansion needed.
        // Do not share a source value, root, WHO, provenance, or mutable record.
        construction_shape_entry* entry=nullptr;std::uint64_t key=0;
        if(prior.empty()&&overrides.size()>=8){
            ++model.construction_shape_requests;
            if(construction_shapes.empty())construction_shapes.resize(1024);
            key=construction_shape_key(overrides,override_steps);
            entry=&construction_shapes[static_cast<std::size_t>(key)&(construction_shapes.size()-1)];
            if(entry->owner&&entry->owner!=owner&&entry->hash==key){const auto shape=model.path_program(entry->owner);
                if(same_construction_shape(shape,overrides,override_steps)){
                    prior.reserve(overrides.size());const auto root=types.named(owner);
                    for(std::size_t i=0;i<shape.size();++i){const auto& item=overrides[i];const auto source=shape[i].path;
                        const auto words=model.objects.path(source)->steps.count;std::uint32_t path=0;
                        require(model.objects.reuse_construction_path(root,source,item.leaf,path),"Shared construction selector emission");
                        prior.push_back({path,commit_construction_value(item.value,bytes)});model.construction_shared_words+=words;}
                    ++model.construction_shape_hits;model.construction_shape_ops+=shape.size();return;
                }
            }
        }
        bool fallback=!prior.empty();
        if(!bytes.empty()&&!fallback){
            auto& prefixes=override_prefixes;prefixes.clear();
            for(const auto& item:overrides)if(item.value.kind==V::byte_array)
                prefixes.push_back(model.objects.selector_hash(select(override_steps,item.steps)));
            std::sort(prefixes.begin(),prefixes.end());
            fallback=std::adjacent_find(prefixes.begin(),prefixes.end())!=prefixes.end();
            if(!fallback)for(const auto& item:overrides)if(item.value.kind!=V::byte_array){
                const auto path=select(override_steps,item.steps);
                if(!path.empty()&&path.back().kind==semantic_step_kind::array_index&&std::binary_search(prefixes.begin(),prefixes.end(),model.objects.selector_hash(path.first(path.size()-1)))){fallback=true;break;}
            }
        }
        if(fallback){
            if(!bytes.empty()){
                ++model.bulk_fallback_records;
                std::vector<resolved_override> expanded;
                std::vector<semantic_step> scratch;
                const auto leaf=types.intrinsic(I::char_type);
                for(const auto& item:overrides){
                    if(item.value.kind!=V::byte_array){expanded.push_back(item);continue;}
                    const auto prefix=select(override_steps,item.steps);scratch.assign(prefix.begin(),prefix.end());scratch.push_back({0,semantic_step_kind::array_index,{}});
                    const auto data=std::span<const std::uint8_t>{bytes}.subspan(item.value.low,item.value.operand);
                    for(std::size_t i=0;i<data.size();++i){scratch.back().value=i;expanded.push_back({append_selectors(override_steps,std::span<const semantic_step>{scratch}),char_value(data[i]),leaf});}
                }
                overrides=std::move(expanded);
            }
            // Only repeated declarations can enter here with a prior program.
            // Expand prior runs in-place in logical first-insertion order. The
            // byte arena is append-only; retired ranges need no reclamation.
            if(std::any_of(prior.begin(),prior.end(),[](const auto& x){return x.value.kind==V::byte_array;})){
                std::vector<header_path_instruction> expanded;const auto root=types.named(owner),leaf=types.intrinsic(I::char_type);
                for(const auto& instruction:prior){
                    if(instruction.value.kind!=V::byte_array){expanded.push_back(instruction);continue;}
                    const auto data=model.copy_bytes(instruction);auto scratch=model.objects.steps(instruction.path);scratch.push_back({0,semantic_step_kind::array_index,{}});
                    for(std::size_t i=0;i<data.size();++i){scratch.back().value=i;std::uint32_t path=0;require(model.objects.append_program_path(root,scratch,leaf,path),"Repeated constructor byte path");expanded.push_back({path,char_value(data[i])});}
                    ++model.bulk_expanded_prior;
                }
                prior=std::move(expanded);
            }
        }
        const auto old=prior.size();
        if(overrides.size()>0x3fffffffu-old)throw status_failure{server_status::io_error};std::size_t capacity=8;while(capacity/2<old+overrides.size())capacity*=2;
        auto& slots=override_slots;slots.assign(capacity,override_entry{});const auto mask=capacity-1;
        auto vacant=[&](std::uint64_t h){auto p=static_cast<std::size_t>(h)&mask;while(slots[p].index)p=(p+1)&mask;return p;};
        for(std::size_t i=0;i<old;++i){const auto h=model.objects.selector_hash(prior[i].path);slots[vacant(h)]={h,i+1};}
        // A repeated definition may override a value several times before its
        // final value is compared with the prior definition.
        std::vector<semantic_value> previous_values(old);std::vector<std::uint8_t> touched(old);
        for(const auto& item:overrides){const auto steps=select(override_steps,item.steps);const auto h=model.objects.selector_hash(steps);auto p=static_cast<std::size_t>(h)&mask;
            while(slots[p].index){const auto i=slots[p].index-1;if(slots[p].hash==h&&model.objects.path_matches(prior[i].path,steps))break;p=(p+1)&mask;}
            if(slots[p].index){const auto i=slots[p].index-1;if(i<old){touched[i]=1;previous_values[i]=item.value;}else prior[i].value=item.value;continue;}
            std::uint32_t path=0;require(model.objects.append_program_path_hashed(types.named(owner),steps,item.leaf,h,path),"Nested constructor path emission");auto value=item.value;
            value=commit_construction_value(value,bytes);
            prior.push_back({path,value});slots[p]={h,prior.size()};
        }
        for(std::size_t i=0;i<old;++i)if(touched[i]&&prior[i].value!=previous_values[i])fail("Nested constructor default conflicts with Graph");
        // Only register an equally sized normalized program. A fingerprint is
        // only a candidate filter; later mutation of a prior owner is harmless: hits
        // always compare its current complete program and immutable ranges.
        if(entry&&prior.size()==overrides.size())*entry={key,owner};
    }
    operand initializer(identity_ref owner,T target,bool member,const record_name_index* names=nullptr,std::vector<aggregate_value>* nested=nullptr,std::vector<binding_draft>* bindings=nullptr,std::uint32_t member_index=0,std::vector<semantic_step>* aggregate_steps=nullptr,std::vector<semantic_step>* aggregate_target=nullptr){operand o;if(!at(K::assign)&&!at(K::l_brace))return o;o.location=loc();take(K::assign);const auto* d=types.derived(target);const bool ref=d&&reference(d->kind);
        if(member&&ref&&at(K::identifier)&&strings.get(token.identifier)=="unconnected"){advance();return o;}
        const bool braces=take(K::l_brace);if(braces&&take(K::r_brace))return o;o.explicit_value=true;
        if(at(K::string_literal)){parse_string(target,o);if(braces)expect(K::r_brace,"Header Parser V2 expected '}' after member initializer");return o;}
        if(braces&&aggregate_type(target)){if(!nested||!bindings||!aggregate_steps||!aggregate_target)fail("Header static aggregate initialization is unsupported",F::unsupported);operand item;item.location=o.location;aggregate_target->clear();aggregate_target->push_back({member_index,semantic_step_kind::member,{}});aggregate(owner,target,item,*nested,*aggregate_steps,*bindings,*aggregate_target);return o;}
        bool ref_name=false;
        if(at(K::identifier)&&ref){identity_ref e;semantic_value val;const auto n=token.identifier;ref_name=(names&&names->contains(n.value()))||(!types.enum_constant(owner,n,false,e,val)&&!visible(owner,n,identity_kind::type)&&!visible(owner,n,identity_kind::namespace_scope));}
        if(ref&&(ref_name||at(K::kw_this))){if(take(K::kw_this))expect(K::dot,"Expected '.' after this in reference binding");o.reference_at=loc();o.reference=identifier("Reference initializer must name another member");advance();if(nested&&(at(K::dot)||at(K::l_bracket))){o.relative=relative_path(o.reference);o.reference={};}}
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
    struct static_lookup_entry {std::uint64_t key=0,epoch=0;identity_ref result{};};
    mutable std::array<static_lookup_entry,2048> static_lookup{};
    std::uint64_t static_lookup_epoch=1;
    void invalidate_static_lookup() noexcept {if(++static_lookup_epoch==0){static_lookup.fill({});static_lookup_epoch=1;}}
    identity_ref static_object(identity_ref owner,string_id name) const noexcept {
        if(!static_scope_name)return {};
        const auto key=(std::uint64_t{owner.value()}<<32)|name.value();
        auto h=key;h^=h>>33;h*=0xff51afd7ed558ccdULL;h^=h>>33;
        auto& e=static_lookup[static_cast<std::size_t>(h)&(static_lookup.size()-1)];
        if(e.epoch==static_lookup_epoch&&e.key==key)return e.result;
        const auto result=static_object_walk(owner,name);e={key,static_lookup_epoch,result};return result;
    }
    identity_ref static_object_walk(identity_ref owner,string_id name) const noexcept{if(!static_scope_name)return {};for(auto current=owner;current;){auto inner=ids.find(current,static_scope_name,identity_kind::namespace_scope);if(inner){const auto id=ids.find(inner,name,identity_kind::object);const auto* obj=model.objects.object(model.objects.find_object(id));if(obj&&(obj->state&semantic_objects::internal_static))return id;}identity_record r;if(!ids.record(current,r))break;current=r.parent;}return {};}
    void static_decl(identity_ref owner){advance();auto t=parse_type(owner);const auto l=loc();const auto name=identifier("Expected Header static object name");advance();arrays(t);if(!t.complete&&!t.indirect)fail("Header static object requires a complete type");auto o=initializer(owner,t.type,false);if(o.reference||o.value.kind==V::object_binding)fail("Header static object initializer requires a scalar constant or zero initialization",F::unsupported);if(!at(K::semicolon))fail("Expected ';' after Header static object",F::syntax);if(!static_scope_name){const auto text="<static-root:"+std::to_string(root_file.value())+">";require(strings.intern(text,static_scope_name),"Header static scope");}const auto inner=resolve(owner,static_scope_name,identity_kind::namespace_scope,"Header static scope");const auto id=resolve(inner,name,identity_kind::object,"Header static object identity");std::uint32_t slot=0;require(model.objects.add_object(id,t.type,semantic_objects::internal_static|(o.explicit_value?semantic_objects::explicit_initial:0),o.value,slot),"Conflicting Header static object declaration");if(!o.bytes.empty())initialize_bytes(id,t.type,o.bytes);contribution(id,l,header_contribution_kind::object);invalidate_static_lookup();advance();}
    void bind_member(const std::vector<semantic_member>& members,std::vector<semantic_value>& values,std::uint32_t target,std::uint32_t source,header_location l){const auto* to=types.derived(members[target].type);T from=members[source].type;if(const auto* d=types.derived(from);d&&reference(d->kind))from=d->child;if(!to||!reference(to->kind)||to->child!=from)fail_at(l,"Reference binding type does not match bound member type");values[target]={0,0,source+1,V::member_binding};}
    bool word(std::string_view v)const noexcept{return at(K::identifier)&&strings.get(token.identifier)==v;}
    void attributes(string_id& member,std::int64_t& origin,string_id* parameter=nullptr){
        while(take(K::l_bracket)){
            expect(K::l_bracket,"Expected '[[' for record attribute");if(!word("cw"))fail("Unsupported record attribute namespace",F::unsupported);advance();
            expect(K::scope,"Expected '::' in record attribute");if(!word("index"))fail("Unsupported cw record attribute",F::unsupported);if(member)fail("Duplicate cw::index attribute");advance();expect(K::l_paren,"Expected '(' after cw::index");
            if(at(K::identifier)){const auto first=token.identifier;advance();if(at(K::r_paren))member=first;else if(parameter)*parameter=first;else fail("cw::index lower bound must be an integer or an integer template parameter");}else origin=expression();
            if(!member){expect(K::comma,"Expected ',' before cw::index backing member");member=identifier("Expected backing member name in cw::index");advance();}
            expect(K::r_paren,"Expected ')' after cw::index backing member");expect(K::r_bracket,"Expected ']]' after cw::index");expect(K::r_bracket,"Expected ']]' after cw::index");
        }
    }
    void record(identity_ref owner,unsigned depth,string_id index_member={},std::int64_t index_origin=0){header_sample_clock sample(profile?&profile->record:nullptr);selector_frame selector_scope{selectors,selectors.size()};selector_frame typed_scope{typed_targets,typed_targets.size()};if(depth>256)fail("Header record nesting exceeds supported depth",F::unsupported);const auto l=loc();const R r=at(K::kw_struct)?R::structure:at(K::kw_class)?R::class_type:R::union_type;advance();attributes(index_member,index_origin);const auto name=identifier("Header Parser V2 expected a record name");auto id=resolve(owner,name,identity_kind::type,"Header Parser V2 record identity could not be resolved");if(model.alias(id))fail("Record conflicts with a derived-type alias");if(template_name(id))fail("Concrete record conflicts with a template name");if(record_families.size()<=id.slot())record_families.resize(static_cast<std::size_t>(id.slot())+1);auto& family=record_families[id.slot()];const auto f=static_cast<std::uint8_t>(r==R::union_type?2:1);if(family&&family!=f)fail("Header Parser V2 record key conflicts with prior declaration");family=f;advance();auto& scratch=acquire_record();frame_guard frame{active_frames};auto& bases=scratch.bases;
        if(take(K::colon)){if(r==R::union_type)fail("Union types cannot have base classes");for(;;){A a=default_access(r);bool seen=false,virtual_seen=false;while((!seen&&access_start(kind()))||(!virtual_seen&&at(K::kw_virtual))){if(at(K::kw_virtual)){virtual_seen=true;advance();}else {seen=true;a=access();}}if(virtual_seen)fail("Virtual base classes are not implemented in CXX-CLASS-ABI-V1",F::unsupported);const auto t=parse_type(owner);const auto b=type_who(t.type);const auto* info=types.find(b);if(!info||!info->defined||info->kind!=semantic_named_kind::record||info->record_kind==R::union_type)fail("Base class must name a complete non-union record type");if(std::any_of(bases.begin(),bases.end(),[&](const auto& p){return p.who==b;}))fail("Direct base class is duplicated");bases.push_back({b,a,0,0});if(!take(K::comma))break;}}
        if(at(K::semicolon)){if(!bases.empty())fail("A base-specifier list requires a record definition",F::syntax);contribution(id,l,header_contribution_kind::declaration);advance();return;}
        expect(K::l_brace,"Header Parser V2 expected '{' after record name");require(types.declare_record(id,r),"Header Parser V2 record definition conflicts with G");auto& members=scratch.members;auto& values=scratch.values;auto& names=scratch.names;
        auto& waiting=scratch.waiting;std::unordered_map<std::uint32_t,std::vector<std::size_t>> waiting_by_name;std::unordered_map<std::uint32_t,std::uint32_t> generations;
        std::unordered_map<std::uint32_t,operand> pending_direct;std::unordered_map<std::uint32_t,std::vector<nested_operand>> pending_nested;auto& overrides=scratch.overrides;auto& override_steps=scratch.override_steps;auto& override_scratch=scratch.override_scratch;auto& override_bytes=scratch.override_bytes;auto& aggregate_ops=scratch.aggregate_ops;auto& bindings=scratch.bindings;bool constructor_seen=false,declares_virtual=false,base_polymorphic=false;for(const auto& base:bases){const auto* b=types.find(base.who);base_polymorphic|=b&&b->polymorphic;}A a=default_access(r);
        auto apply=[&](std::uint32_t target,const operand& o){if(auto generation=generations.find(target);generation!=generations.end())++generation->second;if(!o.reference){if(!types.normalize_enum_constant(members[target].type,o.enum_owner,o.value)||!compatible(types,members[target].type,o.value))fail_at(o.location,"Header Parser V2 construction value is incompatible with its field");values[target]=o.value;return;}
            const auto* ref=types.derived(members[target].type);if(!ref||!reference(ref->kind))fail_at(o.reference_at,"Value construction requires a scalar constant, not a member name",F::unsupported);
            if(auto it=names.find(o.reference.value());it!=names.end())bind_member(members,values,target,it->second,o.reference_at);else{waiting_by_name[o.reference.value()].push_back(waiting.size());waiting.push_back({target,o.reference,o.reference_at,generations.try_emplace(target,1).first->second});values[target]={};}};
        auto direct=[&](string_id name,operand o){if(auto it=names.find(name.value());it!=names.end())apply(it->second,o);else{if(auto prior=pending_direct.find(name.value());prior!=pending_direct.end())o.member_initializer|=prior->second.member_initializer;pending_direct.insert_or_assign(name.value(),o);}};
        auto nested=[&](const nested_operand& item){if(item.op.relative&&item.path.empty()){bindings.push_back({target_selectors(item.root),item.op.relative,{},item.op.location,item.op.address});return;}auto root=names.find(item.root.value());if(root==names.end()){pending_nested[item.root.value()].push_back(item);return;}if(item.op.relative){bindings.push_back({target_selectors(item.root,item.path),item.op.relative,relative_static(id,item.op.relative),item.op.location,item.op.address});return;}auto t=members[root->second].type;override_scratch.clear();override_scratch.push_back({root->second,semantic_step_kind::member,{}});
            for(const auto& step:item.path){if(step.name){if(t.kind()!=semantic_type_kind::named)fail_at(item.op.location,"Nested constructor path requires direct record fields",F::unsupported);const auto who=type_who(t);const auto* entry=types.find(who);if(!entry||entry->kind!=semantic_named_kind::record)fail_at(item.op.location,"Nested constructor target record is invalid");std::uint32_t local=prepared_types::no_member;if(const auto* field=types.lookup_member(*entry,step.name,local)){override_scratch.push_back({local,semantic_step_kind::member,{}});t=field->type;}else{auto f=constructor_field(who,step.name);if(!f.type||!f.accessible)fail_at(item.op.location,"Nested constructor field does not exist or is inaccessible");override_scratch.insert(override_scratch.end(),f.path.begin(),f.path.end());t=f.type;}}else{const auto* array=types.derived(t);if(!array||array->kind!=D::bounded_array)fail_at(item.op.location,"Constructor array index requires a bounded array");if(step.index>=array->extent)fail_at(item.op.location,"Constructor array index is outside the declared bound");t=array->child;override_scratch.push_back({step.index,semantic_step_kind::array_index,{}});}}
            if(!scalar_leaf(t)||!types.normalize_enum_constant(t,item.op.enum_owner,item.op.value)||!compatible(types,t,item.op.value))fail_at(item.op.location,"Nested constructor assignment requires a writable scalar field and scalar constant",F::unsupported);overrides.push_back({append_selectors(override_steps,std::span<const semantic_step>{override_scratch}),item.op.value,t});};
        auto string_target=[&](const nested_operand& item){const auto root=names.find(item.root.value());if(root==names.end())fail("Unknown constructor string target");auto type=members[root->second].type;override_scratch.clear();override_scratch.push_back({root->second,semantic_step_kind::member,{}});
            for(const auto& step:item.path){if(step.name){const auto who=type_who(type);const auto* entry=types.find(who);std::uint32_t local=prepared_types::no_member;if(const auto* field=entry?types.lookup_member(*entry,step.name,local):nullptr){type=field->type;override_scratch.push_back({local,semantic_step_kind::member,{}});}else{const auto inherited=constructor_field(who,step.name);if(!inherited.type||!inherited.accessible)fail("Invalid constructor string target field");type=inherited.type;override_scratch.insert(override_scratch.end(),inherited.path.begin(),inherited.path.end());}}else{const auto* array=types.derived(type);if(!array||array->kind!=D::bounded_array||step.index>=array->extent)fail("Invalid constructor string target index");type=array->child;override_scratch.push_back({step.index,semantic_step_kind::array_index,{}});}}
            const auto* array=types.derived(type);if(!array||array->kind!=D::bounded_array||array->child!=types.intrinsic(I::char_type))fail("Constructor string assignment requires a bounded char array");return type;};
        auto string_emit=[&](std::span<const std::uint8_t> bytes,T array){
            ++model.string_batches;model.string_byte_values+=bytes.size();
            if(bytes.empty()||bytes.size()>(std::numeric_limits<std::uint32_t>::max)()-override_bytes.size())throw status_failure{server_status::io_error};
            const auto begin=static_cast<std::uint32_t>(override_bytes.size());override_bytes.insert(override_bytes.end(),bytes.begin(),bytes.end());
            overrides.push_back({append_selectors(override_steps,std::span<const semantic_step>{override_scratch}),{begin,0,static_cast<std::uint32_t>(bytes.size()),V::byte_array},array});
        };
        while(!at(K::r_brace)&&!at(K::invalid)){if(take(K::semicolon))continue;if(access_start(kind())){a=access();expect(K::colon,"Header Parser V2 expected ':' after access specifier");continue;}if(at(K::kw_enum)){enumeration(id);continue;}if(at(K::kw_static))fail("Static data members and static methods are not part of the current instance ABI slice",F::unsupported);const bool virtual_prefix=take(K::kw_virtual);
            if(take(K::tilde)){if(!at(K::identifier)||token.identifier!=name)fail("Destructor name must match its record",F::syntax);advance();method_tail(virtual_prefix,base_polymorphic,declares_virtual);continue;}
            if(take(K::kw_explicit)&&!at(K::kw_operator))fail("explicit is supported here only on conversion operator declarations",F::unsupported);
            if(take(K::kw_operator)){(void)parse_type(owner);method_tail(virtual_prefix,base_polymorphic,declares_virtual,true);continue;}
            if(at(K::kw_template))fail("Nested template declarations are unsupported",F::unsupported);
            if(at(K::kw_struct)||at(K::kw_class)||at(K::kw_union)||at(K::kw_typedef)||at(K::kw_using))fail("V5 Header nested record/alias grammar is not migrated",F::unsupported);
            // A self-pointer is legal; a by-value incomplete type fails in parse_type.
            resolved_type t;if(at(K::identifier)&&token.identifier==name){advance();if(at(K::l_paren)){if(virtual_prefix)fail("Constructor cannot be virtual",F::syntax);constructor(id,constructor_seen,names,direct,nested,string_target,string_emit);continue;}contribution(id,loc(),header_contribution_kind::dependency);t=type_tail(named_type(id),false,false);}else t=parse_type(id);if(at(K::kw_operator)||(at(K::identifier)&&token.identifier==name)){named_operator(name,virtual_prefix,base_polymorphic,declares_virtual);continue;}bool grouped=false;D group=D::pointer;if(take(K::l_paren)){grouped=true;if(at(K::star))group=D::pointer;else if(at(K::ampersand))group=D::lvalue_reference;else if(at(K::logical_and))group=D::rvalue_reference;else fail("Header Parser V2 grouped data declarator requires *, & or &&",F::unsupported);advance();}
            const auto ml=loc();const auto mn=identifier("Header Parser V2 expected a data-member name");if(replay)for(const auto& b:replay->bindings)if(b.first==mn)fail("Member declaration shadows a template parameter");advance();if(grouped)expect(K::r_paren,"Header Parser V2 expected ')' after grouped declarator name");if(!grouped&&at(K::l_paren)){method_tail(virtual_prefix,base_polymorphic,declares_virtual);continue;}if(virtual_prefix)fail("virtual must declare a member function",F::syntax);if(t.type==types.intrinsic(I::void_type))fail("A data member cannot have void type");arrays(t);if(grouped){if(t.is_reference)fail("Pointer/reference to reference is not valid C++");t.type=wrap(t.type,group,0,"Header Parser V2 grouped declarator produces an invalid type");}
            if(names.contains(mn.value()))fail_at(ml,"Header Parser V2 data-member name is duplicated");aggregate_ops.clear();auto o=initializer(id,t.type,true,&names,&aggregate_ops,&bindings,static_cast<std::uint32_t>(members.size()),&override_steps,&scratch.aggregate_target);if(at(K::comma))fail("Header Parser V2 multiple data declarators are not part of the current Header subset",F::unsupported);expect(K::semicolon,"Header Parser V2 expected ';' after data member");const auto index=static_cast<std::uint32_t>(members.size());const bool index_grew=names.emplace(mn.value(),index);if(profile){++profile->member_names;profile->record_index_grows+=index_grew;}members.push_back({mn,t.type,a,{}});values.push_back({});if(o.relative){const semantic_step step{index,semantic_step_kind::member,{}};bindings.push_back({append_selectors(typed_targets,std::span<const semantic_step>{&step,1}),o.relative,{},o.location,false,t.type});note_selector_peak();}else if(o.explicit_value||o.reference)apply(index,o);
            if(!o.bytes.empty()){override_scratch.clear();override_scratch.push_back({index,semantic_step_kind::member,{}});string_emit(o.bytes,t.type);}
            for(const auto& item:aggregate_ops){
                if(!item.accessible)fail_at(o.location,"Nested constructor field does not exist or is inaccessible");
                if(!scalar_leaf(item.leaf)||!types.normalize_enum_constant(item.leaf,item.enum_owner,item.value)||!compatible(types,item.leaf,item.value))fail_at(o.location,"Nested constructor assignment requires a writable scalar field and scalar constant",F::unsupported);
                overrides.push_back({item.steps,item.value,item.leaf});++model.aggregate_prepared_values;
            }
            if(auto pending=pending_direct.find(mn.value());pending!=pending_direct.end()){apply(index,pending->second);pending_direct.erase(pending);}
            if(auto group_ops=pending_nested.find(mn.value());group_ops!=pending_nested.end()){auto ops=std::move(group_ops->second);pending_nested.erase(group_ops);for(auto& item:ops)nested(item);}
            // Resolve only pending forward names; record order and first error are retained.
            if(auto pending_group=waiting_by_name.find(mn.value());pending_group!=waiting_by_name.end()){for(auto i:pending_group->second){auto& p=waiting[i];if(p.generation==generations.at(p.target))bind_member(members,values,p.target,index,p.at);p.name={};}waiting_by_name.erase(pending_group);}
        }
        expect(K::r_brace,"Header Parser V2 expected '}' after record body");
        if(!pending_direct.empty()&&bases.empty()){auto it=std::min_element(pending_direct.begin(),pending_direct.end(),[](const auto& x,const auto& y){return x.second.location.range.offset<y.second.location.range.offset;});fail_at(it->second.location,"Header Parser V2 constructor target is not a field of this record");}
        if(!pending_nested.empty()){const nested_operand* earliest=nullptr;for(const auto& group_ops:pending_nested)for(const auto& item:group_ops.second)if(!earliest||item.op.location.range.offset<earliest->op.location.range.offset)earliest=&item;fail_at(earliest->op.location,"Constructor target is not a field of this record");}
        for(const auto& p:waiting){if(!p.name||p.generation!=generations.at(p.target))continue;const auto object=static_object(id,p.name);const auto* entry=model.objects.object(model.objects.find_object(object));if(!entry)fail_at(p.at,"Reference binding names neither a member nor a visible Header static object");const auto* to=types.derived(members[p.target].type);if(!to||!reference(to->kind)||to->child!=entry->type)fail_at(p.at,"Header static reference binding type mismatch");values[p.target]={0,0,object.value(),V::object_binding};contribution(object,p.at,header_contribution_kind::dependency);}
        if(!at(K::semicolon))fail("Header Parser V2 expected ';' after record definition",F::syntax);std::uint16_t index_slot=0;if(index_member){const auto it=names.find(index_member.value());const auto* array=it==names.end()?nullptr:types.derived(members[it->second].type);if(it==names.end()||it->second>=0x3fffu||!array||array->kind!=D::bounded_array)fail("cw::index must name a bounded array member of the record");if(index_origin< -8388608||index_origin>8388607)fail("cw::index lower bound exceeds the supported range");index_slot=static_cast<std::uint16_t>(it->second+1);const auto bits=static_cast<std::uint32_t>(index_origin);for(unsigned j=0;j<3;++j)members[it->second].origin[j]=static_cast<std::uint8_t>(bits>>(8*j));}
        server_status definition_status;{phase_clock clock(profile?&profile->type_commit_ns:nullptr);definition_status=types.define_record(id,r,members,values,bases,declares_virtual,index_slot);}if(definition_status==invalid)report_conflict(id,r,members,values,bases,declares_virtual,index_slot,l);require(definition_status,"Header Parser V2 record definition conflicts with G");
        for(const auto& item:pending_direct){const auto& o=item.second;auto field=constructor_field(id,strings.find(strings.spelling(item.first)));if(!o.body_assignment||o.member_initializer||o.reference||!field.type||!field.accessible)fail_at(o.location,"Header Parser V2 constructor target is not an accessible unambiguous inherited field");if(!scalar_leaf(field.type)||!types.normalize_enum_constant(field.type,o.enum_owner,o.value)||!compatible(types,field.type,o.value)||o.value.kind>V::real)fail_at(o.location,"Inherited constructor assignment requires a scalar constant",F::unsupported);overrides.push_back({append_selectors(override_steps,std::span<const semantic_step>{field.path}),o.value,field.type});}
        publish_path_program(id,overrides,override_steps,override_bytes);publish_bindings(id,bindings);contribution(id,l,header_contribution_kind::definition);advance();
    }
    // Source grammar remains separate. Existing Header grammar, type parser,
    // canonical specialization registry and semantic destinations are shared.
    semantic_value source_scalar(identity_ref owner,identity_ref& enum_owner){
        if(at(K::identifier)){
            if(visible(owner,token.identifier,identity_kind::object))fail("A scalar constant cannot read a Source object value",F::unsupported);
            return enum_constant(owner,enum_owner);
        }
        if(take(K::kw_true))return semantic_value::constant(V::unsigned_integer,1);
        if(take(K::kw_false)||take(K::kw_nullptr))return {};
        const bool neg=at(K::minus);if(neg||at(K::plus))advance();
        if(!at(K::pp_number))fail("Source initializer requires a scalar constant",F::unsupported);
        const auto text=token.source.spelling;
        if(text.find_first_of(".eE")!=std::string_view::npos){
            double value=0;const auto parsed=std::from_chars(text.data(),text.data()+text.size(),value,std::chars_format::general);
            if(parsed.ec!=std::errc{}||parsed.ptr!=text.data()+text.size())fail("Invalid floating literal",F::unsupported);
            if(neg)value=-value;advance();return semantic_value::constant(V::real,std::bit_cast<std::uint64_t>(value));
        }
        std::uint64_t value=0;const auto parsed=std::from_chars(text.data(),text.data()+text.size(),value,10);
        if(parsed.ec!=std::errc{}||parsed.ptr!=text.data()+text.size())fail("Only decimal integer literals are supported",F::unsupported);
        if(neg&&value>(std::uint64_t{1}<<63))fail("Signed integer overflows");
        advance();return semantic_value::constant(neg?V::signed_integer:V::unsigned_integer,neg?std::uint64_t{0}-value:value);
    }
    void source_arrays(resolved_type& t){
        std::array<std::uint64_t,32> dimensions{};std::size_t count=0;
        if(t.is_reference&&at(K::l_bracket))fail("Arrays of references are not valid Source object declarations",F::unsupported);
        while(take(K::l_bracket)){
            if(count==dimensions.size())fail("Source array declarator has too many dimensions",F::unsupported);
            if(!at(K::pp_number))fail("Source array bound requires a decimal integer literal",F::syntax);
            const auto text=token.source.spelling;std::uint64_t n=0;const auto parsed=std::from_chars(text.data(),text.data()+text.size(),n,10);
            if(parsed.ec!=std::errc{}||parsed.ptr!=text.data()+text.size()||!n)fail("Source array bound must be a positive decimal integer");
            dimensions[count++]=n;advance();expect(K::r_bracket,"Expected ']' after Source array bound");
        }
        while(count)t.type=wrap(t.type,D::bounded_array,dimensions[--count],"Source array type cannot be represented in G");
    }
    // Absolute Source endpoint: existing WHO plus normalized typed selectors.
    // Scratch vectors retain capacity between statements; no textual path keys.
    struct source_endpoint {
        identity_ref who; T root,leaf; header_location location;
        std::vector<semantic_step> steps;
        void reset(){who={};root={};leaf={};location={};steps.clear();}
    };
    source_endpoint source_target,source_referent;
    K source_peek(){K next=K::invalid;const auto s=input->peek_source_kind(next);if(!succeeded(s))throw status_failure{s};return next;}
    void source_depth(const source_endpoint& e){if(e.steps.size()>128)fail("Source endpoint too deep",F::unsupported);}
    void source_deref(source_endpoint& e){
        const auto selected=selector_type(e.leaf,e.steps);const auto* d=types.derived(selected);
        if(!d||d->kind!=D::pointer)fail("Dereference requires a pointer");
        e.steps.push_back({0,semantic_step_kind::dereference,{}});e.leaf=d->child;source_depth(e);
    }
    void source_index(source_endpoint& e){
        auto type=selector_type(e.leaf,e.steps);std::int64_t origin=0;
        const auto* array=types.derived(type);
        if(!array||array->kind!=D::bounded_array){
            index_ancestry.clear();index_selected.clear();T field;
            if(!indexed_field(type_who(type),index_ancestry,index_selected,field,origin)||!field)fail("Index requires bounded array");
            e.steps.insert(e.steps.end(),index_selected.begin(),index_selected.end());type=selector_type(field,e.steps);array=types.derived(type);
        }
        if(!array||array->kind!=D::bounded_array)fail("Index requires bounded array");
        advance();const bool negative=take(K::minus);
        if(!at(K::pp_number))fail("Array index requires decimal integer",F::syntax);
        const auto text=token.source.spelling;std::int64_t value=0;const auto parsed=std::from_chars(text.data(),text.data()+text.size(),value);
        if(parsed.ec!=std::errc{}||parsed.ptr!=text.data()+text.size()||value<0)fail("Array index out of range");
        const auto logical=negative?-value:value;
        if(logical<origin)fail("Array index out of range");
        const auto offset=static_cast<std::uint64_t>(logical)-static_cast<std::uint64_t>(origin);
        if(offset>=array->extent)fail("Array index out of range");
        e.steps.push_back({offset,semantic_step_kind::array_index,{}});e.leaf=array->child;source_depth(e);
        advance();expect(K::r_bracket,"Expected ']'");
    }
    void source_suffix(source_endpoint& e){
        while(at(K::dot)||at(K::arrow)||at(K::l_bracket)||(at(K::pp_number)&&token.source.spelling.starts_with('.'))){
            if(e.steps.size()>=128)fail("Source endpoint too deep",F::unsupported);
            if(at(K::pp_number))fail("Numeric member selectors are unsupported; use an ordinary C++ member or array index",F::syntax);
            if(at(K::l_bracket)){source_index(e);continue;}
            if(at(K::arrow))source_deref(e);
            const auto t=selector_type(e.leaf,e.steps);const auto owner=type_who(t);const auto* record=types.find(owner);
            if(!record||!record->defined||record->kind!=semantic_named_kind::record)fail("Member access requires record type");
            contribution(owner,loc(),header_contribution_kind::dependency);
            advance();const auto name=identifier("Expected member identifier after '.'");
            const auto begin=e.steps.size();
            if(!source_member(owner,name,e.steps,e.leaf))fail("Member not found in Header G");
            auto defining=owner;
            for(std::size_t i=begin;i+1<e.steps.size();++i){const auto bases=types.bases(defining);const auto& step=e.steps[i];if(step.kind!=semantic_step_kind::base||step.value>=bases.size())throw status_failure{invalid};defining=bases[static_cast<std::size_t>(step.value)].who;}
            if(defining!=owner)contribution(defining,loc(),header_contribution_kind::dependency);
            source_depth(e);e.location=loc();advance();
        }
    }
    void source_read_endpoint(identity_ref owner,source_endpoint& e,identity_ref prebound={},unsigned depth=0,T prebound_type={}){
        if(depth>=128)fail("Source endpoint too deep",F::unsupported);
        unsigned stars=0;while(at(K::star)){if(++stars>=128)fail("Source endpoint too deep",F::unsupported);advance();}
        if(take(K::l_paren)){source_read_endpoint(owner,e,{},depth+1);expect(K::r_paren,"Expected ')' after Source endpoint");source_suffix(e);}
        else{
            const auto name=identifier("Expected Source object identifier");const auto who=prebound?prebound:visible(owner,name,identity_kind::object);
            auto root=prebound_type;
            if(!root){const auto* obj=model.objects.object(model.objects.find_object(who));if(!obj)fail("Source object is not defined in G");root=obj->type;}
            e.reset();e.who=who;e.root=e.leaf=root;e.location=loc();contribution(who,e.location,header_contribution_kind::dependency);
            advance();source_suffix(e);
        }
        while(stars--){source_deref(e);}
    }
    semantic_endpoint source_canonical(const source_endpoint& e){
        if(e.steps.size()==1&&e.steps.front().kind==semantic_step_kind::member)
            return {e.who,semantic_endpoint_ref::member(static_cast<std::uint32_t>(e.steps.front().value))};
        std::uint32_t slot=0;require(model.objects.intern_resolved_path(e.root,e.steps,e.leaf,slot),"Invalid Source endpoint path");
        return {e.who,semantic_endpoint_ref::path(slot)};
    }
    // Same compatibility and base conversion services as Header binding rules.
    void source_convert_address(T pointer,source_endpoint& e){
        if(const auto* r=types.derived(e.leaf);r&&reference(r->kind)){e.steps.push_back({0,semantic_step_kind::dereference,{}});e.leaf=r->child;source_depth(e);}
        const auto* d=types.derived(without_cv(pointer));
        if(!d||d->kind!=D::pointer)fail("Address assignment requires a pointer target");
        if(binding_compatible(d->child,e.leaf,true))return;
        base_steps.clear();if(!public_base_path(e.leaf,d->child,base_steps)||e.steps.size()+base_steps.size()>128)fail("Pointer base conversion is absent, inaccessible or ambiguous");
        e.steps.insert(e.steps.end(),base_steps.begin(),base_steps.end());e.leaf=without_cv(d->child);
    }
    bool source_pointer(T t) const noexcept {const auto* d=types.derived(without_cv(t));return d&&d->kind==D::pointer;}
    void source_commit(source_endpoint& target,source_endpoint* source,semantic_value value){
        const auto to=source_canonical(target);const auto from=source?source_canonical(*source):semantic_endpoint{};
        if(source_pointer(target.leaf)){
            // V4 commit_queued wraps a failed binding commit in a generic
            // semantic diagnostic; the scalar commit retains its detail.
            if(source&&model.objects.initialization_at(to))fail("Source reference binding cannot be represented in G");
            if(!source&&model.objects.link_at(to))fail("Switching a Source pointer between a literal and an address binding is not supported",F::unsupported);
        }
        bool replaced=false;std::uint32_t link=0;semantic_endpoint previous{};
        if(source)require(model.objects.bind(from,to,link,replaced,&previous),"Source reference binding cannot be represented in G");
        else require(model.objects.initialize(to,value,replaced),"Source initialization cannot be represented in G");
        if(source&&replaced){if(model.source_writes.size()>=UINT32_MAX)throw std::length_error("binding event overflow");model.superseded_bindings.push_back({static_cast<std::uint32_t>(model.source_writes.size()),previous});}
        model.source_writes.push_back({to,root_file,target.location,link,replaced});
        if(replaced)model.source_warnings.push_back({target.location,source!=nullptr});
    }
    // Source byte_array uses canonical String Table IDs, NOT Header program
    // arena offsets. Full writes have no mask; partial writes retain unwritten
    // constructor cells. All lengths are explicit, including embedded NULs.
    semantic_value source_byte_value(std::string_view data,std::string_view mask,std::uint64_t extent){
        if(!extent||extent>(std::numeric_limits<std::uint32_t>::max)()||data.size()>extent||mask.size()>(extent+7)/8)throw status_failure{invalid};
        while(!data.empty()&&data.back()==0)data.remove_suffix(1);
        string_id bytes,writes;
        if(!data.empty())require(strings.intern(data,bytes),"Source byte array data");
        if(!mask.empty())require(strings.intern(mask,writes),"Source byte array mask");
        return {bytes.value(),writes.value(),static_cast<std::uint32_t>(extent),V::byte_array};
    }
    void source_string_literal(std::string& bytes,std::uint64_t bound){
        while(at(K::string_literal)){
            const auto text=token.source.spelling;
            if(text.size()<2||text.front()!='"'||text.back()!='"')fail("Only narrow string literals are supported",F::unsupported);
            for(std::size_t i=1;i+1<text.size();++i){
                unsigned char b=static_cast<unsigned char>(text[i]);
                if(b=='\\'){
                    if(++i+1>=text.size())fail("Incomplete string escape",F::syntax);
                    switch(text[i]){
                    case 'n':b=10;break;case 'r':b=13;break;case 't':b=9;break;
                    case '\\':b='\\';break;case '"':b='"';break;case '\'':b='\'';break;
                    case 'a':b=7;break;case 'b':b=8;break;case 'f':b=12;break;case 'v':b=11;break;
                    default:{
                        const auto digit=[](char c,bool hex){return (c>='0'&&c<=(hex?'9':'7'))||(hex&&((c>='a'&&c<='f')||(c>='A'&&c<='F')));};
                        const bool hex=text[i]=='x';
                        if(!hex&&!digit(text[i],false))fail("Unsupported Source string escape",F::unsupported);
                        const std::size_t begin=hex?i+1:i;auto end=begin;
                        while(end+1<text.size()&&digit(text[end],hex)&&(hex||end-begin<3))++end;
                        if(end==begin)fail("Empty hexadecimal string escape",F::syntax);
                        unsigned code=0;const auto parsed=std::from_chars(text.data()+begin,text.data()+end,code,hex?16:8);
                        if(parsed.ec!=std::errc{}||parsed.ptr!=text.data()+end||code>255)fail("String escape exceeds byte range");
                        b=static_cast<unsigned char>(code);i=end-1;break;
                    }}
                }
                if(bytes.size()+1>=bound)fail("String exceeds char array bound");
                bytes.push_back(static_cast<char>(b));
            }
            advance();
        }
    }
    void source_byte_commit(semantic_endpoint to,header_location where,semantic_value v,bool partial,bool overwritten){
        bool replaced=false;
        require(model.objects.initialize(to,v,replaced),"Source initialization cannot be represented in G");
        if(partial)replaced=overwritten;
        model.source_writes.push_back({to,root_file,where,0,replaced});
        if(replaced)model.source_warnings.push_back({where,false});
    }
    void source_assign_string(source_endpoint& target){
        const auto* array=types.derived(without_cv(target.leaf));
        if(!array||array->kind!=D::bounded_array||!array->extent||array->child!=types.intrinsic(I::char_type))fail("String initializer requires bounded char array");
        const auto extent=array->extent;
        std::string data;source_string_literal(data,extent);
        if(!at(K::semicolon))fail("Expected ';' after string",F::syntax);
        const auto to=source_canonical(target);
        source_byte_commit(to,target.location,source_byte_value(data,{},extent),false,false);
    }
    bool source_char_scalar(T type,semantic_value v) const noexcept{
        if(type!=types.intrinsic(I::char_type))return false;
        if(v.kind==V::zero)return true;
        if(v.kind==V::unsigned_integer)return v.bits()<=255;
        if(v.kind==V::signed_integer){const auto n=std::bit_cast<std::int64_t>(v.bits());return n>=-128&&n<=127;}
        return false;
    }
    // Cold path, triggered only for a scalar char array element. Re-resolve
    // the parent with the checked resolver, not a guessed type/ordinal.
    void source_edit_char(source_endpoint& target,semantic_value v){
        const auto index=target.steps.back().value;target.steps.pop_back();
        T parent;
        if(!model.objects.resolve_path(target.root,target.steps,parent))throw status_failure{invalid};
        const auto* array=types.derived(parent);
        if(!array||array->kind!=D::bounded_array||array->child!=types.intrinsic(I::char_type)||index>=array->extent||array->extent>(std::numeric_limits<std::uint32_t>::max)())throw status_failure{invalid};
        const auto extent=array->extent;target.leaf=parent;
        const auto to=source_canonical(target);
        const auto* old=model.objects.initialization_at(to);
        if(old&&(old->value.kind!=V::byte_array||old->value.operand!=extent))throw status_failure{invalid};
        // Copy both strings before interning, since insertion may invalidate
        // borrowed String Table views. No pointer to a mutable G row escapes.
        std::string data=old&&old->value.low?std::string(strings.spelling(old->value.low)):std::string{};
        const bool full=old&&!old->value.high;
        std::string mask=old&&old->value.high?std::string(strings.spelling(old->value.high)):std::string{};
        const auto i=static_cast<std::size_t>(index);const auto bit=1u<<(i%8);
        const bool overwritten=full||(i/8<mask.size()&&(static_cast<unsigned char>(mask[i/8])&bit));
        if(i>=data.size())data.resize(i+1,0);
        data[i]=static_cast<char>(static_cast<unsigned char>(v.bits()));
        if(!full){if(i/8>=mask.size())mask.resize(i/8+1,0);mask[i/8]=static_cast<char>(static_cast<unsigned char>(mask[i/8])|bit);}
        source_byte_commit(to,target.location,source_byte_value(data,mask,extent),true,overwritten);
    }
    void source_assignment(identity_ref owner,identity_ref prebound={},T prebound_type={}){
        auto& target=source_target;auto& source=source_referent;source_read_endpoint(owner,target,prebound,0,prebound_type);
        const auto* q=types.derived(target.leaf);if(q&&q->kind==D::const_qualified)fail("Source assignment cannot modify a const object");
        expect(K::assign,"Expected '=' after Source target");
        if(take(K::ampersand)){
            source_read_endpoint(owner,source);source_convert_address(target.leaf,source);
            if(!at(K::semicolon))fail("Expected ';' after pointer address assignment",F::syntax);
            source_commit(target,&source,{});
        }else if(q&&q->kind==D::pointer&&(at(K::identifier)||at(K::star)||at(K::l_paren))){
            source_read_endpoint(owner,source);
            const auto* array=types.derived(without_cv(source.leaf));
            if(array&&reference(array->kind))array=types.derived(without_cv(array->child));
            if(array&&array->kind==D::bounded_array){(void)selector_type(source.leaf,source.steps);source.steps.push_back({0,semantic_step_kind::array_index,{}});source.leaf=array->child;source_depth(source);}
            else source_deref(source);
            source_convert_address(target.leaf,source);
            if(!at(K::semicolon))fail("Expected ';' after pointer assignment",F::syntax);
            source_commit(target,&source,{});
        }else if(const auto* ref=types.derived(target.leaf);ref&&reference(ref->kind)){
            const auto referent=ref->child;source_read_endpoint(owner,source);
            if(!binding_compatible(referent,source.leaf,false)){
                const auto pointer=wrap(referent,D::pointer,0,"Reference conversion type");source_convert_address(pointer,source);
                if(!binding_compatible(referent,source.leaf,false))fail("Reference link types differ");
            }
            if(!at(K::semicolon))fail("Expected ';' after Source link",F::syntax);
            source_commit(target,&source,{});
        }else{
            if(at(K::string_literal)){source_assign_string(target);advance();return;}
            identity_ref enum_owner;const auto value=source_scalar(owner,enum_owner);
            if(!at(K::semicolon))fail("Expected ';' after Source value",F::syntax);
            if(!types.normalize_enum_constant(target.leaf,enum_owner,value)||!compatible(types,target.leaf,value))fail("Source initializer type mismatch");
            if(target.leaf==types.intrinsic(I::char_type)&&!target.steps.empty()&&target.steps.back().kind==semantic_step_kind::array_index&&source_char_scalar(target.leaf,value))source_edit_char(target,value);
            else source_commit(target,nullptr,value);
        }
        advance();
    }
    // Parser retains only the first location of each unresolved extern.
    // Object Domain independently owns the pending-slot eligibility check.
    std::unordered_map<std::uint32_t,header_location> source_externs;
    void source_validate_externs() const {
        if(source_externs.size()!=model.objects.pending_extern_count())throw status_failure{invalid};
        const header_location* earliest=nullptr;
        for(const auto& item:source_externs){const auto& at=item.second;
            if(!earliest||at.file.value()<earliest->file.value()||
                (at.file==earliest->file&&at.range.offset<earliest->range.offset))earliest=&at;
        }
        if(earliest)fail_at(*earliest,"Source extern object has no definition");
    }
    void source_object(identity_ref owner,bool is_extern=false){
        const auto declaration=loc();auto t=parse_type(owner);
        if(!types.contains(t.type))fail_at(declaration,"Source object requires a concrete type");
        if(without_cv(t.type)==types.intrinsic(I::void_type))fail("Source objects cannot have void type");
        const auto where=loc();const auto name=identifier("Expected object name");advance();source_arrays(t);
        if(is_extern&&(at(K::assign)||at(K::l_brace)))fail("Extern Source object cannot have an initializer",F::unsupported);
        // Address initializers use the same absolute endpoint/commit contract.
        semantic_value value{};identity_ref enum_owner{};bool explicit_value=false,address=false;
        const bool assigned=take(K::assign);const bool braces=take(K::l_brace);
        if(assigned||braces){
            if(!braces||!at(K::r_brace)){
                if(take(K::ampersand)){source_read_endpoint(owner,source_referent);source_convert_address(t.type,source_referent);address=true;}
                else{if(at(K::string_literal))fail("Source initializer requires a scalar constant",F::unsupported);if(t.is_reference)fail("Source declaration initializer outside 15B scalar/address subset",F::unsupported);
                    value=source_scalar(owner,enum_owner);explicit_value=true;}
            }
            if(braces)expect(K::r_brace,"Expected '}' after object initializer");
        }
        if(!at(K::semicolon))fail("Expected ';' after object",F::syntax);
        if(explicit_value&&(!types.normalize_enum_constant(t.type,enum_owner,value)||!compatible(types,t.type,value)))fail("Object initializer type mismatch");
        const auto id=resolve(owner,name,identity_kind::object,"Source object identity");
        const auto existing=model.objects.find_object(id);std::uint32_t slot=0;
        const auto flags=explicit_value?semantic_objects::explicit_initial:0u;
        if(is_extern){
            bool created=false;
            require(model.objects.declare_extern_object(id,t.type,slot,created),existing?"Extern Source object type conflicts with existing WHO":"Cannot register extern Source WHO");
            if(created&&!source_externs.emplace(id.value(),declaration).second)throw status_failure{invalid};
            advance();return; // no definition contribution for extern
        }
        if(existing){
            const auto it=source_externs.find(id.value());
            if(it==source_externs.end())fail("Duplicate Source object definition");
            require(model.objects.complete_extern_object(id,t.type,flags,value,slot),"Source definition conflicts with extern WHO");source_externs.erase(it);
        }else require(model.objects.add_object(id,t.type,flags,value,slot),"Source object conflicts with existing G");
        contribution(id,where,header_contribution_kind::object);
        if(address){source_target.reset();source_target.who=id;source_target.root=source_target.leaf=t.type;source_target.location=declaration;source_commit(source_target,&source_referent,{});}
        advance();
    }
    void source_scope(identity_ref owner,bool closing,unsigned depth){
        if(depth>=256)fail("Source namespace nesting exceeds supported depth",F::unsupported);
        // One positive, unambiguous target in this invocation only. No retained
        // object pointer, no RHS reuse, no cache across declaration/namespace.
        struct target_context {string_id name;identity_ref who;T type;};
        target_context previous{};
        while(!at(K::invalid)){
            if(at(K::identifier)&&previous.who&&previous.name==token.identifier){
                source_assignment(owner,previous.who,previous.type);continue;
            }
            previous={};
            if(closing&&take(K::r_brace))return;
            if(take(K::semicolon))continue;
            if(take(K::kw_namespace)){
                const auto name=identifier("Expected Source namespace name");const auto ns=resolve(owner,name,identity_kind::namespace_scope,"Source namespace identity");
                advance();expect(K::l_brace,"Expected '{' after Source namespace");source_scope(ns,true,depth+1);continue;
            }
            if(take(K::kw_extern)){source_object(owner,true);continue;}
            if(at(K::star)||at(K::l_paren)){source_assignment(owner);continue;}
            if(at(K::identifier)){
                const auto name=token.identifier;const auto target=visible(owner,name,identity_kind::object);
                if(target){
                    bool declaration=false;
                    const bool ambiguous=bool(visible(owner,name,identity_kind::type))||bool(visible(owner,name,identity_kind::namespace_scope));
                    if(ambiguous){
                        const auto next=source_peek();declaration=next!=K::dot&&next!=K::l_bracket&&next!=K::assign;
                    }
                    if(!declaration){source_assignment(owner,target);if(!ambiguous)previous={name,target,source_target.root};continue;}
                }
            }
            if(at(K::kw_template)||at(K::kw_struct)||at(K::kw_class)||at(K::kw_union)||at(K::kw_typedef)||at(K::kw_using)||at(K::kw_enum)||at(K::kw_static))fail("Source supports only declared objects, assignments, links and namespaces in 15B",F::unsupported);
            if(!builtin(kind())&&!at(K::identifier)&&!at(K::kw_const)&&!at(K::kw_volatile))fail("Source statement outside 15B subset",F::unsupported);
            source_object(owner);
        }
        if(closing)fail("Expected '}' after Source namespace",F::syntax);
    }
    void scope(identity_ref owner,bool closing,unsigned depth){if(depth>256)fail("Header Parser V2 namespace nesting exceeds supported depth",F::unsupported);while(!at(K::invalid)){if(closing&&take(K::r_brace))return;if(take(K::semicolon))continue;switch(kind()){
        case K::kw_namespace:{advance();const auto n=identifier("Header Parser V2 expected a namespace name");auto id=resolve(owner,n,identity_kind::namespace_scope,"Header Parser V2 namespace identity could not be resolved");advance();expect(K::l_brace,"Header Parser V2 expected '{' after namespace name");scope(id,true,depth+1);break;}
        case K::kw_typedef:typedef_decl(owner);break;case K::kw_using:using_decl(owner);break;case K::kw_enum:enumeration(owner);break;case K::kw_static:static_decl(owner);break;case K::kw_struct:case K::kw_class:case K::kw_union:record(owner,depth);break;
        case K::kw_template:template_decl(owner);break;default:fail("Header Parser V2 token is outside the initial supported grammar",F::unsupported);}}
        if(closing)fail("Header Parser V2 expected closing '}'",F::syntax);
    }
};
}
// No second semantic model. The only publish point is after both phases.
server_status compile_project_semantics(const project_configuration& cfg,const frontend_physical& physical,const frontend_contextual& contextual,operation_id operation,diagnostic_collection& diagnostics,std::unique_ptr<header_compilation>& out,project_semantic_profile* timing){
    out.reset();if(timing)*timing={};
    using clock=std::chrono::steady_clock;
    try{
        const auto begin=clock::now();auto candidate=std::make_unique<header_compilation>();parser p(*candidate,cfg,contextual,nullptr,nullptr);
        std::size_t root=0;
        for(auto id:cfg.headers()){
            if(root>=contextual.roots().size()||contextual.roots()[root].file!=id)throw rejected{{id,{}},F::semantic,"Header root ordering mismatch"};
            semantic_token_input input(cfg,physical,contextual,contextual.roots()[root++],candidate->strings);p.root(input,id);
        }
        p.finish_header_phase();candidate->objects.finish_programs();
        const auto header_end=clock::now();
        if(timing){timing->header_ms=std::chrono::duration<double,std::milli>(header_end-begin).count();timing->header_objects=candidate->objects.object_count();timing->header_types=candidate->types.size();timing->header_template_replays=candidate->template_replays;}
        for(auto id:cfg.sources()){
            if(root>=contextual.roots().size()||contextual.roots()[root].file!=id)throw rejected{{id,{}},F::semantic,"Source root ordering mismatch"};
            semantic_token_input input(cfg,physical,contextual,contextual.roots()[root++],candidate->strings);p.source_root(input,id);
        }
        if(root!=contextual.roots().size())throw rejected{{},F::semantic,"Contextual root count mismatch"};
        p.finish_source_phase();candidate->objects.finish_programs();
        binding20b4::finalize(*candidate,cfg);
        for(const auto& w:candidate->source_warnings){
            const auto* file=cfg.find(w.location.file);if(!file)throw status_failure{invalid};
            const auto sid=diagnostics.add_source(file->path,std::string(cfg.snapshot(w.location.file)));
            diagnostics.emit(diagnostic(cw::server::diagnostics::project_duplicate_initialization,operation)
                .location(diagnostics.locate(sid,w.location.range.offset,w.location.range.length))
                .detail(w.binding?"Duplicate Source reference binding; last binding wins":"Duplicate Source initializer; last value wins").build());
        }
        if(timing)timing->source_ms=std::chrono::duration<double,std::milli>(clock::now()-header_end).count();
        out=std::move(candidate);return server_status::success;
    }catch(const rejected& e){try{if(const auto* file=cfg.find(e.location.file)){const auto s=diagnostics.add_source(file->path,std::string(cfg.snapshot(e.location.file)));emit_compiler_failure(diagnostics,operation,e.kind,diagnostics.locate(s,e.location.range.offset,e.location.range.length),e.detail);}else emit_compiler_failure(diagnostics,operation,e.kind,{},e.detail);}catch(...){return server_status::io_error;}return invalid;}
    catch(const status_failure& e){return e.status;}catch(...){return server_status::io_error;}
}
server_status compile_headers(const project_configuration& cfg,const frontend_physical& physical,const frontend_contextual& contextual,operation_id operation,diagnostic_collection& diagnostics,std::unique_ptr<header_compilation>& out,std::string* conflict_report,semantic_program_mode mode,header_execution_profile* profile){
    // The accepted new compilation owns the only current Header result.
    // All borrowers of the old result must have been released by the caller.
    out.reset();
    if(profile)*profile={};
    try{if(conflict_report)conflict_report->clear();auto candidate=std::make_unique<header_compilation>(mode);parser p(*candidate,cfg,contextual,conflict_report,profile);std::size_t root=0;for(auto id:cfg.headers()){if(root>=contextual.roots().size()||contextual.roots()[root].file!=id)throw rejected{{id,{}},F::semantic,"Header root ordering mismatch"};semantic_token_input input(cfg,physical,contextual,contextual.roots()[root++],candidate->strings,profile?&profile->input:nullptr);p.root(input,id);}if(root+cfg.sources().size()!=contextual.roots().size())throw rejected{{},F::semantic,"Contextual root count mismatch"};p.finish();candidate->objects.finish_programs();out=std::move(candidate);return server_status::success;}
    catch(const rejected& e){try{if(const auto* file=cfg.find(e.location.file)){const auto s=diagnostics.add_source(file->path,std::string(cfg.snapshot(e.location.file)));emit_compiler_failure(diagnostics,operation,e.kind,diagnostics.locate(s,e.location.range.offset,e.location.range.length),e.detail);}else emit_compiler_failure(diagnostics,operation,e.kind,{},e.detail);}catch(...){return server_status::io_error;}return invalid;}
    catch(const status_failure& e){return e.status;}
    catch(...){return server_status::io_error;}
}
}
