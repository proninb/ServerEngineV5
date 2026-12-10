#pragma once
// 20B4 research consumer: Windows x64, pack 8. No persisted format or dense link list.
#include "project/semantic/header_compiler.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <cstddef>
#include <vector>
namespace cw::server::physical20b {
using T=semantic_type_ref; using I=semantic_intrinsic; using D=semantic_derived_kind; using V=semantic_value_kind;
using U=std::uint64_t;
struct unsupported : std::runtime_error {using std::runtime_error::runtime_error;};
inline void check(bool b,const char* detail){if(!b)throw unsupported(detail);}
inline U add(U a,U b){check(b<=UINT64_MAX-a,"offset overflow");return a+b;}
inline U mul(U a,U b){check(!a||b<=UINT64_MAX/a,"extent overflow");return a*b;}
inline U align(U n,U a){check(a&&!(a&(a-1)),"invalid alignment");return add(n,a-1)&~(a-1);}
inline identity_ref named(T t){return t.kind()==semantic_type_kind::named?identity_ref::from_raw(0x80000000u|t.payload()):identity_ref{};}
inline bool cv(D k){return k==D::const_qualified||k==D::volatile_qualified;}
inline bool ref(D k){return k==D::lvalue_reference||k==D::rvalue_reference;}
struct layout {U size=0,extent=0,alignment=1;bool empty=false,poly=false;std::vector<U> members,bases;};
inline layout intrinsic(I i){U s=0;switch(i){case I::bool_type:case I::char_type:case I::signed_char:case I::unsigned_char:case I::char8_type:s=1;break;case I::wchar_type:case I::char16_type:case I::signed_short:case I::unsigned_short:s=2;break;case I::char32_type:case I::signed_int:case I::unsigned_int:case I::signed_long:case I::unsigned_long:case I::float_type:s=4;break;case I::signed_long_long:case I::unsigned_long_long:case I::double_type:case I::long_double_type:case I::nullptr_type:s=8;break;default:throw unsupported("unsized intrinsic");}layout out;out.size=out.extent=out.alignment=s;return out;}
class layout_compiler {
    const prepared_types& types;std::unordered_map<std::uint32_t,layout> done;std::unordered_map<std::uint32_t,std::string> failed;std::unordered_set<std::uint32_t> visiting;
public:
    explicit layout_compiler(const prepared_types& t):types(t){}
    std::size_t count()const{return done.size();}
    const layout& get(T t,unsigned depth=0){
        check(depth<128&&bool(t),"invalid type or layout depth");const auto key=t.value();
        if(auto i=done.find(key);i!=done.end())return i->second;
        if(auto i=failed.find(key);i!=failed.end())throw unsupported(i->second);
        check(visiting.insert(key).second,"recursive by-value type");
        try{auto l=build(t,depth);visiting.erase(key);return done.emplace(key,std::move(l)).first->second;}
        catch(const unsupported& e){visiting.erase(key);failed.emplace(key,e.what());throw;}
        catch(...){visiting.erase(key);throw;}
    }
private:
    layout build(T t,unsigned depth){
        if(t.kind()==semantic_type_kind::intrinsic)return intrinsic(static_cast<I>(t.payload()));
        if(auto* d=types.derived(t)){
            if(d->kind==D::pointer||ref(d->kind))return intrinsic(I::nullptr_type);
            if(cv(d->kind))return get(d->child,depth+1);
            check(d->kind==D::bounded_array&&d->extent,"unsupported array shape");const auto& child=get(d->child,depth+1);layout out;out.size=out.extent=mul(child.size,d->extent);out.alignment=child.alignment;return out;
        }
        const auto id=named(t);const auto* r=types.find(id);check(r&&r->defined,"incomplete named type");
        if(r->kind!=semantic_named_kind::record){auto l=intrinsic(r->storage);if(r->kind==semantic_named_kind::enumeration){const auto k=r->storage;const bool sign=k==I::char_type||k==I::signed_char||k==I::signed_short||k==I::signed_int||k==I::signed_long||k==I::signed_long_long;const unsigned width=static_cast<unsigned>(l.size*8);const auto members=types.members(id);for(std::uint32_t j=0;j<members.size();++j){auto v=types.construction(id,j);auto bits=v.bits();const bool negative=v.kind==V::signed_integer&&(bits>>63);check(negative?(sign&&(width==64||bits>=U{0}-(U{1}<<(width-1)))):(sign?bits<=((U{1}<<(width-1))-1):(width==64||bits<=(U{1}<<width)-1)),"enum ABI range");}}return l;}
        const auto bs=types.bases(id);const auto ms=types.members(id);const bool uni=r->record_kind==semantic_record_kind::union_type;
        check(!uni||(bs.empty()&&!r->polymorphic),"invalid union shape");layout out;out.poly=r->polymorphic;out.members.resize(ms.size());out.bases.resize(bs.size());
        std::size_t primary=bs.size();bool all_empty=true;std::unordered_set<std::uint32_t> direct;
        for(std::size_t i=0;i<bs.size();++i){const auto& b=bs[i];check(!(b.flags&1)&&direct.insert(b.who.value()).second,"virtual or duplicate base");const auto* br=types.find(b.who);check(br&&br->kind==semantic_named_kind::record&&br->record_kind!=semantic_record_kind::union_type,"invalid base type");const auto& l=get(types.named(b.who),depth+1);out.alignment=(std::max)(out.alignment,l.alignment);all_empty&=l.empty;if(l.poly&&primary==bs.size())primary=i;}
        for(const auto& m:ms)out.alignment=(std::max)(out.alignment,get(m.type,depth+1).alignment);
        check(primary==bs.size()||out.poly,"inconsistent polymorphic base");if(out.poly)out.alignment=(std::max)(out.alignment,U{8});
        U cursor=0,union_size=0,previous_empty_end=0;bool previous_empty=false;
        auto place=[&](std::size_t i){const auto& l=get(types.named(bs[i].who),depth+1);auto offset=align(cursor,l.alignment);if(l.empty&&previous_empty&&offset<=previous_empty_end)offset=add(previous_empty_end,1);out.bases[i]=offset;cursor=add(offset,l.empty?l.extent:l.size);previous_empty=l.empty;if(l.empty)previous_empty_end=cursor;};
        if(primary!=bs.size()){out.bases[primary]=0;cursor=get(types.named(bs[primary].who),depth+1).size;for(std::size_t i=0;i<bs.size();++i)if(i!=primary&&get(types.named(bs[i].who),depth+1).poly)place(i);for(std::size_t i=0;i<bs.size();++i)if(!get(types.named(bs[i].who),depth+1).poly)place(i);}
        else{if(out.poly)cursor=align(8,out.alignment);for(std::size_t i=0;i<bs.size();++i)place(i);}
        for(std::size_t i=0;i<ms.size();++i){const auto& l=get(ms[i].type,depth+1);if(uni){out.members[i]=0;union_size=(std::max)(union_size,l.size);}else{out.members[i]=align(cursor,l.alignment);cursor=add(out.members[i],l.size);}}
        out.extent=uni?union_size:cursor;out.size=align((std::max)(U{1},out.extent),out.alignment);check(out.size<=UINT32_MAX,"record size overflow");out.empty=!uni&&!out.poly&&all_empty&&ms.empty();return out;
    }
};
struct endpoint {U offset=0;T type;};
inline T unqual(const prepared_types& ts,T t){while(auto* d=ts.derived(t)){if(!cv(d->kind))break;t=d->child;}return t;}
inline endpoint resolve(const header_compilation& g,layout_compiler& lc,T root,std::span<const semantic_step> steps){endpoint out{0,root};for(const auto& s:steps){out.type=unqual(g.types,out.type);const auto& l=lc.get(out.type);if(s.kind==semantic_step_kind::member){auto ms=g.types.members(named(out.type));check(s.value<ms.size()&&s.value<l.members.size(),"member path invalid");out.offset=add(out.offset,l.members[static_cast<std::size_t>(s.value)]);out.type=ms[static_cast<std::size_t>(s.value)].type;}else if(s.kind==semantic_step_kind::base){auto bs=g.types.bases(named(out.type));check(s.value<bs.size()&&s.value<l.bases.size(),"base path invalid");out.offset=add(out.offset,l.bases[static_cast<std::size_t>(s.value)]);out.type=g.types.named(bs[static_cast<std::size_t>(s.value)].who);}else if(s.kind==semantic_step_kind::array_index){auto* d=g.types.derived(out.type);check(d&&d->kind==D::bounded_array&&s.value<d->extent,"array path invalid");out.offset=add(out.offset,mul(s.value,lc.get(d->child).size));out.type=d->child;}else throw unsupported("dereference path requires dependency planner");}return out;}
inline endpoint resolve(const header_compilation& g,layout_compiler& lc,T root,semantic_endpoint_ref e){check(bool(e),"invalid endpoint");if(e.is_member()){const semantic_step s{e.payload(),semantic_step_kind::member,{}};return resolve(g,lc,root,std::span{&s,1});}if(e.is_pair()){const semantic_step s[]{e.pair_step(0),e.pair_step(1)};return resolve(g,lc,root,s);}check(e.is_path(),"invalid path tag");const auto* p=g.objects.path(e.payload());check(p&&p->root==root,"path root mismatch");const auto steps=g.objects.steps(e.payload());auto result=resolve(g,lc,root,steps);check(result.type==p->value,"path leaf mismatch");return result;}
// Physical endpoint program: offset until each dereference, then final tail.
// Every word is an ABI offset. No semantic identities or pointers survive.
struct address_program {std::vector<U> dereferences;U tail=0;};
struct typed_program {address_program address;T type;};
inline std::vector<semantic_step> endpoint_steps(const header_compilation& g,T root,semantic_endpoint_ref e){
    check(bool(e),"invalid endpoint");if(e.is_member())return {{e.payload(),semantic_step_kind::member,{}}};
    if(e.is_pair())return {e.pair_step(0),e.pair_step(1)};check(e.is_path(),"invalid endpoint tag");
    const auto* p=g.objects.path(e.payload());check(p&&p->root==root,"path root mismatch");return g.objects.steps(e.payload());
}
inline typed_program lower(const header_compilation& g,layout_compiler& lc,T root,semantic_endpoint_ref e){
    typed_program out{{},root};auto steps=endpoint_steps(g,root,e);
    for(const auto& step:steps){if(step.kind==semantic_step_kind::dereference){auto* d=g.types.derived(unqual(g.types,out.type));check(d&&(ref(d->kind)||d->kind==D::pointer)&&!step.value,"invalid dereference");out.address.dereferences.push_back(out.address.tail);out.address.tail=0;out.type=d->child;}
        else{auto q=resolve(g,lc,out.type,std::span{&step,1});out.address.tail=add(out.address.tail,q.offset);out.type=q.type;}}
    if(e.is_path())check(g.objects.path(e.payload())->value==out.type,"path leaf mismatch");return out;
}
struct store {U offset=0,extent=0;std::string bytes,mask;};
struct binding {U target=0,source=0;bool absolute=false;}; // declaration default only
using selector_key=std::vector<std::pair<unsigned,U>>;
struct dynamic_target {address_program address;selector_key selector;};
struct graph_binding {U target=0;address_program source;bool target_absolute=false,source_absolute=false;std::uint32_t dynamic=0;}; // dynamic is one-based
struct execution_metrics {U deferred_instances=0,early_resolutions=0,duplicate_dynamic_selectors=0;};
struct binding_occurrence {U origin=0;std::uint32_t descriptor=0;friend bool operator==(const binding_occurrence&,const binding_occurrence&)=default;};
struct binding_conflict {U target;binding_occurrence loser,winner;bool early_overwrite=false;};
// Optional sparse journal: no source strings, no Diagnostic calls, no SHM changes.
struct binding_trace {std::vector<binding_conflict> conflicts;};
struct binding_origin {identity_ref owner;std::uint32_t ordinal=0,event=UINT32_MAX;};
struct dynamic_store {U root=0;address_program address;store value;};
struct repeat {U offset=0,stride=0,count=0;std::uint32_t recipe=0;unsigned kind=0;U ordinal=0;};
struct recipe {U size=0;std::vector<repeat> children;std::vector<store> stores;std::vector<binding> bindings;std::vector<std::uint32_t> graph;bool reference=false;U canonical=0;std::uint8_t phases=0;};
struct placement {U offset=0;std::uint32_t recipe=0;bool graph_enabled=true;};
struct plan {
    U bytes=0;std::vector<recipe> recipes;std::vector<placement> objects,canonical_roots;std::vector<store> patches,object_defaults;std::vector<dynamic_store> dynamic_patches;std::vector<std::pair<bool,std::size_t>> patch_order;
    std::vector<graph_binding> graph;std::vector<dynamic_target> dynamic_targets;std::vector<std::uint32_t> links; // explicit IDs only; no implicit instance table
    std::vector<U> object_priority; // source-object tree order; not per binding instance
    std::vector<binding_origin> provenance; // optional, per descriptor, NOT per instance
    std::size_t recipe_operations()const{std::size_t n=0;for(const auto& r:recipes)n+=r.children.size()+r.stores.size()+r.bindings.size()+r.graph.size()+(r.reference?1:0);return n;}
    void execute(std::span<std::byte> image,execution_metrics* metrics=nullptr,binding_trace* trace=nullptr)const{
        if(metrics)*metrics={};if(trace)trace->conflicts.clear();
        check(sizeof(void*)==8&&std::endian::native==std::endian::little,"executor requires little-endian x64");check(bytes==image.size(),"image size mismatch");const U base_address=reinterpret_cast<std::uintptr_t>(image.data());check(base_address%8==0&&base_address>0&&bytes<UINT64_MAX-base_address&&base_address+bytes<UINT64_MAX-UINT32_MAX,"image alignment or marker collision");std::fill(image.begin(),image.end(),std::byte{});
        auto range=[&](U p,U n){check(p<=bytes&&n<=bytes-p,"physical range invalid");};
        auto word=[&](U p){range(p,8);U w=0;std::memcpy(&w,image.data()+p,8);return w;};
        auto put=[&](U p,U w){range(p,8);std::memcpy(image.data()+p,&w,8);};
        auto address=[&](U q){range(q,1);return add(base_address,q);};
        auto native=[&](U v){return v>=base_address&&v-base_address<bytes;};
        auto pending=[](U v){return v>=UINT64_MAX-UINT32_MAX;};
        auto write=[&](U base,const store& s){const U p=add(base,s.offset);range(p,s.extent);check(s.bytes.size()<=s.extent&&s.mask.size()<=s.extent/8+(s.extent%8!=0),"invalid store payload");if(s.mask.empty()){std::fill_n(image.data()+p,static_cast<std::size_t>(s.extent),std::byte{});if(!s.bytes.empty())std::memcpy(image.data()+p,s.bytes.data(),s.bytes.size());}else for(U i=0;i<s.extent;++i)if(i/8<s.mask.size()&&(static_cast<unsigned char>(s.mask[static_cast<std::size_t>(i/8)])&(1u<<(i%8))))image[static_cast<std::size_t>(p+i)]=i<s.bytes.size()?std::byte(static_cast<unsigned char>(s.bytes[static_cast<std::size_t>(i)])):std::byte{};};
        auto bind_default=[&](U base,const binding& b){const U p=add(base,b.target);if(pending(word(p)))return;put(p,address(b.absolute?b.source:add(base,b.source)));};
        // Only genuinely dynamic target instances own a sparse runtime record.
        // Direct targets keep descriptor-relative markers in native storage.
        struct deferred {U origin,target;std::uint32_t descriptor;};
        std::vector<deferred> deferred_instances;
        std::map<std::pair<U,std::uint32_t>,std::size_t> deferred_index;
        // Existing sparse early-resolution set now retains the original marker.
        // On a later winning overwrite we can re-resolve source dependencies.
        std::unordered_map<U,U> early_resolved;bool marking_deferred=false,replay_early=false;
        auto occurrence=[&](U p,U w)->binding_occurrence{
            check(pending(w)&&w!=UINT64_MAX,"invalid graph marker");const U id=UINT64_MAX-1-w;
            if(id<graph.size()){const auto& b=graph[static_cast<std::size_t>(id)];check(!b.dynamic&&p>=b.target&&(!b.target_absolute||p==b.target),"invalid instance origin");return {b.target_absolute?0:p-b.target,static_cast<std::uint32_t>(id)};}
            const auto i=id-graph.size();check(i<deferred_instances.size(),"invalid deferred marker");const auto& d=deferred_instances[static_cast<std::size_t>(i)];check(d.target==p&&d.descriptor<graph.size(),"invalid deferred origin");return {d.origin,d.descriptor};
        };
        auto conflict=[&](U target,binding_occurrence loser,binding_occurrence winner,bool early_overwrite=false){if(trace&&loser!=winner)trace->conflicts.push_back({target,loser,winner,early_overwrite});};
        // Explicit descriptors were lowered in project preorder + statement order.
        // Explicit beats Header defaults. Existing owner-first direct structural
        // precedence remains; distinct structural deferred aliases use later claim.
        auto instance_priority=[&](U origin){const auto it=std::upper_bound(objects.begin(),objects.end(),origin,[](U p,const placement& x){return p<x.offset;});check(it!=objects.begin(),"structural origin outside objects");const auto slot=static_cast<std::size_t>((it-objects.begin())-1);return object_priority.empty()?U(slot+1):object_priority.at(slot);};
        auto wins=[&](binding_occurrence incoming,binding_occurrence existing,bool deferred_claim){const bool x=graph[incoming.descriptor].target_absolute,y=graph[existing.descriptor].target_absolute;if(x!=y)return x;if(x)return incoming.descriptor>existing.descriptor;if(!deferred_claim)return false;const auto a=instance_priority(incoming.origin),b=instance_priority(existing.origin);return a==b||a>b;};
        auto mark=[&](U base,std::uint32_t id){check(id<graph.size(),"invalid graph descriptor");const auto& b=graph[id];if(b.dynamic)return;const U p=b.target_absolute?b.target:add(base,b.target);const U w=word(p);
            if(w){const auto old=occurrence(p,w);const binding_occurrence incoming{base,id};if(!wins(incoming,old,false)){conflict(p,incoming,old);return;}conflict(p,old,incoming);}
            put(p,UINT64_MAX-1-id);
        };
        auto resolve_slot=[&](auto&& self,U p,unsigned depth)->U{
            check(depth<1024,"physical dependency depth");const U w=word(p);if(native(w))return w-base_address;
            check(w!=UINT64_MAX,"cyclic physical binding");check(pending(w),"null or invalid dereference");const auto owner=occurrence(p,w);
            const auto& b=graph[owner.descriptor];put(p,UINT64_MAX);U q=b.source_absolute?0:owner.origin;for(U delta:b.source.dereferences)q=self(self,add(q,delta),depth+1);q=add(q,b.source.tail);put(p,address(q));if(marking_deferred)early_resolved.insert_or_assign(p,w);return q;
        };
        // Capture a logical selector's target once in the established deferred
        // marking phase. Arbitration is by physical slot, not by selector hash.
        // Target addresses already captured are not retroactively moved. Source
        // dependency addresses are recalculated after an early winner changes.
        using selector_claims=std::map<selector_key,U>;
        std::map<U,selector_claims> explicit_dynamic_selectors;
        auto defer=[&](U origin,std::uint32_t id,const selector_key& prefix,selector_claims& claimed){
            const auto& b=graph.at(id);if(!b.dynamic)return;const auto& d=dynamic_targets.at(b.dynamic-1);
            selector_key key=prefix;key.insert(key.end(),d.selector.begin(),d.selector.end());
            U target=0;const auto previous=claimed.find(key);
            if(previous!=claimed.end()){if(metrics)++metrics->duplicate_dynamic_selectors;target=previous->second;}
            else{target=b.target_absolute?b.target:origin;for(U delta:d.address.dereferences)target=resolve_slot(resolve_slot,add(target,delta),0);target=add(target,d.address.tail);claimed.emplace(std::move(key),target);}
            const U stored=word(target);check(!stored||native(stored)||(pending(stored)&&stored!=UINT64_MAX),"invalid deferred target storage");
            const auto early=early_resolved.find(target);const U old_marker=pending(stored)?stored:(early==early_resolved.end()?0:early->second);
            const binding_occurrence incoming{origin,id};
            if(old_marker){const auto old=occurrence(target,old_marker);if(!wins(incoming,old,previous==claimed.end())){conflict(target,incoming,old);return;}conflict(target,old,incoming,early!=early_resolved.end());}
            if(early!=early_resolved.end())replay_early=true;
            check(graph.size()+deferred_instances.size()<UINT32_MAX-1,"deferred marker overflow");
            const auto slot=deferred_instances.size();check(deferred_index.emplace(std::pair{origin,id},slot).second,"duplicate deferred occurrence");
            deferred_instances.push_back({origin,target,id});put(target,UINT64_MAX-1-graph.size()-slot);
        };
        auto finish_graph=[&](U origin,std::uint32_t id){const auto& b=graph.at(id);if(b.dynamic){auto i=deferred_index.find({origin,id});if(i!=deferred_index.end())(void)resolve_slot(resolve_slot,deferred_instances[i->second].target,0);}
            else (void)resolve_slot(resolve_slot,b.target_absolute?b.target:add(origin,b.target),0);};
        auto defer_walk=[&](auto&& self,std::uint32_t id,U origin,selector_key& prefix,selector_claims& claimed,unsigned depth)->void{
            check(depth<128&&id<recipes.size(),"invalid deferred recipe");const auto& r=recipes[id];if(!(r.phases&16))return;
            for(auto descriptor:r.graph)defer(origin,descriptor,prefix,claimed);
            for(const auto& child:r.children)if(recipes[child.recipe].phases&16)for(U i=0;i<child.count;++i){check(child.kind!=0,"missing deferred selector kind");prefix.emplace_back(child.kind,add(child.ordinal,i));self(self,child.recipe,add(add(origin,child.offset),mul(i,child.stride)),prefix,claimed,depth+1);prefix.pop_back();}
        };
        // 0 = default stores, 1 = default local bindings, 2 = mark graph,
        // 3 = canonical reference leaves only, 4 = resolve effective graph.
        auto walk=[&](auto&& self,std::uint32_t id,U base,int phase,unsigned depth)->void{check(id<recipes.size()&&depth<128,"invalid recipe");const auto& r=recipes[id];const unsigned bit=phase==4?2:static_cast<unsigned>(phase);if(!(r.phases&(1u<<bit)))return;range(base,r.size);
            if(phase==2)for(auto b:r.graph)mark(base,b); // owner first, then bases/members/array children
            if(phase==4)for(auto descriptor:r.graph)finish_graph(base,descriptor);
            for(const auto& child:r.children)if(recipes[child.recipe].phases&(1u<<bit))for(U i=0;i<child.count;++i)self(self,child.recipe,add(add(base,child.offset),mul(i,child.stride)),phase,depth+1);
            if(phase==0)for(const auto& s:r.stores)write(base,s);else if(phase==1)for(const auto& b:r.bindings)bind_default(base,b);else if(phase==3&&r.reference){if(!pending(word(base)))put(base,address(r.canonical));}
        };
        for(const auto& o:canonical_roots)walk(walk,o.recipe,o.offset,3,0);
        for(auto id:links)mark(0,id);for(const auto& o:objects)if(o.graph_enabled)walk(walk,o.recipe,o.offset,2,0);
        for(const auto& o:objects)walk(walk,o.recipe,o.offset,3,0);
        for(const auto& o:objects)walk(walk,o.recipe,o.offset,0,0);for(const auto& o:objects)walk(walk,o.recipe,o.offset,1,0);
        for(const auto& s:object_defaults)write(0,s);
        marking_deferred=true;
        for(auto id:links)if(graph[id].dynamic)defer(0,id,{},explicit_dynamic_selectors[graph[id].target]);
        for(const auto& o:objects)if(o.graph_enabled&&(recipes[o.recipe].phases&16)){selector_key prefix;selector_claims claimed;if(auto it=explicit_dynamic_selectors.find(o.offset);it!=explicit_dynamic_selectors.end())claimed=std::move(it->second);defer_walk(defer_walk,o.recipe,o.offset,prefix,claimed,0);}
        marking_deferred=false;if(metrics){metrics->deferred_instances=deferred_instances.size();metrics->early_resolutions=early_resolved.size();}
        if(replay_early)for(const auto& [target,marker]:early_resolved)if(native(word(target)))put(target,marker);
        for(auto id:links)finish_graph(0,id);for(const auto& o:objects)if(o.graph_enabled)walk(walk,o.recipe,o.offset,4,0);
        for(const auto& [dynamic,i]:patch_order){if(!dynamic){write(0,patches.at(i));continue;}const auto& s=dynamic_patches.at(i);U q=s.root;for(U d:s.address.dereferences)q=resolve_slot(resolve_slot,add(q,d),0);write(add(q,s.address.tail),s.value);}
    }
};
class compiler {
    const header_compilation& g;layout_compiler lc;plan out;bool capture_provenance;std::unordered_map<std::uint32_t,std::uint32_t> ids;std::vector<U> where;std::unordered_map<std::uint32_t,U> canonical;std::vector<T> canonical_types;std::unordered_set<std::uint32_t> discovered;
    T leaf(T t)const{return unqual(g.types,t);}
    bool pointer(T t)const{auto* d=g.types.derived(leaf(t));return d&&(d->kind==D::pointer||ref(d->kind));}
    bool reference(T t)const{auto* d=g.types.derived(leaf(t));return d&&ref(d->kind);}
    U address(identity_ref who)const{auto slot=g.objects.find_object(who);check(slot&&slot<where.size(),"invalid object WHO");return where[slot];}
    endpoint absolute(semantic_endpoint e){const auto* o=g.objects.object(g.objects.find_object(e.object));check(o!=nullptr,"missing endpoint object");auto p=resolve(g,lc,o->type,e.member);p.offset=add(address(e.object),p.offset);return p;}
    store value(U offset,T t,semantic_value v){
        t=leaf(t);const auto n=lc.get(t).size;store s;s.offset=offset;s.extent=n;
        if(v.kind==V::byte_array){auto* d=g.types.derived(t);check(d&&d->kind==D::bounded_array&&d->child==g.types.intrinsic(I::char_type)&&v.operand==n,"invalid Source byte array");check(v.low<=g.strings.size()&&v.high<=g.strings.size(),"invalid byte string id");if(v.low)s.bytes=g.strings.spelling(v.low);if(v.high)s.mask=g.strings.spelling(v.high);check(s.bytes.size()<=n&&s.mask.size()<=n/8+(n%8!=0),"invalid byte payload");return s;}
        check(v.kind==V::zero||v.kind==V::signed_integer||v.kind==V::unsigned_integer||v.kind==V::real,"unsupported scalar value");check(!reference(t)&&n<=8,"unsupported scalar storage");
        I kind=I::none;if(t.kind()==semantic_type_kind::intrinsic)kind=static_cast<I>(t.payload());else if(auto* r=g.types.find(named(t));r&&r->kind!=semantic_named_kind::record)kind=r->storage;
        auto bits=v.bits();if(kind==I::float_type||kind==I::double_type||kind==I::long_double_type){double d=v.kind==V::real?std::bit_cast<double>(bits):v.kind==V::signed_integer?static_cast<double>(std::bit_cast<std::int64_t>(bits)):static_cast<double>(bits);if(kind==I::float_type)bits=std::bit_cast<std::uint32_t>(static_cast<float>(d));else bits=std::bit_cast<U>(d);}else if(kind==I::bool_type){bits=v.kind==V::real?std::bit_cast<double>(bits)!=0.0:bits!=0;}else{
            check(v.kind!=V::real,"real integer conversion unsupported");
            if(pointer(t)||kind==I::nullptr_type)check(!bits,"nonzero pointer literal");
            else{check(kind!=I::none,"non-scalar store");const bool signed_type=kind==I::char_type||kind==I::signed_char||kind==I::signed_short||kind==I::signed_int||kind==I::signed_long||kind==I::signed_long_long;
                const bool negative=v.kind==V::signed_integer&&(bits>>63);const auto width=static_cast<unsigned>(8*n);
                if(negative)check(signed_type&&(width==64||bits>=U{0}-(U{1}<<(width-1))),"scalar integer range");
                else if(signed_type)check(bits<=((U{1}<<(width-1))-1),"scalar integer range");
                else if(width<64)check(bits<=(U{1}<<width)-1,"scalar integer range");
            }
        }s.bytes.resize(static_cast<std::size_t>(n));for(U i=0;i<n;++i)s.bytes[static_cast<std::size_t>(i)]=static_cast<char>(bits>>(8*i));return s;
    }
    binding make_binding(endpoint target,endpoint source,bool absolute_source){check(pointer(target.type)&&!reference(source.type),"invalid declaration binding");return {target.offset,source.offset,absolute_source};}
    void discover(T t,unsigned depth=0){check(depth<128,"canonical discovery depth");if(!discovered.insert(t.value()).second)return;
        if(auto* d=g.types.derived(t)){if(cv(d->kind)||d->kind==D::bounded_array)discover(d->child,depth+1);else if(ref(d->kind)){if(canonical.emplace(d->child.value(),0).second)canonical_types.push_back(d->child);}return;}
        if(auto id=named(t);id){auto* n=g.types.find(id);check(n&&n->defined,"incomplete canonical type");if(n->kind==semantic_named_kind::record){for(auto b:g.types.bases(id))discover(g.types.named(b.who),depth+1);for(auto m:g.types.members(id))discover(m.type,depth+1);}}}
    std::uint32_t graph_rule(typed_program target,typed_program source,bool abs_target,bool abs_source,U target_root=0,U source_root=0,selector_key selector={}){
        check(pointer(target.type),"invalid graph target type");
        if(reference(source.type)){source.address.dereferences.push_back(source.address.tail);source.address.tail=0;}
        if(abs_source){if(source.address.dereferences.empty())source.address.tail=add(source_root,source.address.tail);else source.address.dereferences[0]=add(source_root,source.address.dereferences[0]);}
        check(out.graph.size()<UINT32_MAX-1,"graph descriptor overflow");const auto slot=static_cast<std::uint32_t>(out.graph.size());std::uint32_t dynamic=0;U target_offset=add(target_root,target.address.tail);
        if(!target.address.dereferences.empty()){check(!selector.empty()&&out.dynamic_targets.size()<UINT32_MAX,"missing dynamic selector or overflow");target_offset=target_root;out.dynamic_targets.push_back({std::move(target.address),std::move(selector)});dynamic=static_cast<std::uint32_t>(out.dynamic_targets.size());}
        out.graph.push_back({target_offset,std::move(source.address),abs_target,abs_source,dynamic});if(capture_provenance)out.provenance.emplace_back();return slot;
    }
    selector_key dynamic_selector(T root,semantic_endpoint_ref e,const typed_program& p){selector_key out_key;if(!p.address.dereferences.empty())for(const auto& step:endpoint_steps(g,root,e))out_key.emplace_back(static_cast<unsigned>(step.kind),step.value);return out_key;}
    binding declaration_chain(identity_ref id,std::span<const semantic_member> members,const layout& l,std::size_t i){
        const auto target=endpoint{l.members[i],members[i].type};auto j=i;
        for(std::size_t n=0;n<=members.size();++n){const auto v=g.types.construction(id,static_cast<std::uint32_t>(j));
            if(v.kind==V::member_binding){check(v.operand&&v.operand<=members.size(),"invalid member chain");j=v.operand-1;if(!reference(members[j].type))return make_binding(target,{l.members[j],members[j].type},false);continue;}
            if(v.kind==V::zero){const auto* d=g.types.derived(leaf(members[j].type));check(d&&ref(d->kind),"invalid reference chain terminal");return {target.offset,canonical.at(d->child.value()),true};}
            if(v.kind==V::object_binding){auto who=identity_ref::from_raw(v.operand);auto* o=g.objects.object(g.objects.find_object(who));check(o!=nullptr,"missing static backing object");return make_binding(target,{address(who),o->type},true);}throw unsupported("invalid member reference chain terminal");}
        throw unsupported("cyclic member reference default");
    }
    std::uint32_t build(T t,unsigned depth=0){
        check(depth<128,"recipe depth");t=leaf(t);if(auto it=ids.find(t.value());it!=ids.end())return it->second;
        const auto& l=lc.get(t);recipe r;r.size=l.size;r.reference=reference(t);if(r.reference)r.canonical=canonical.at(g.types.derived(t)->child.value());
        if(auto* d=g.types.derived(t);d&&d->kind==D::bounded_array){r.children.push_back({0,lc.get(d->child).size,d->extent,build(d->child,depth+1),static_cast<unsigned>(semantic_step_kind::array_index),0});}
        else if(auto id=named(t);id){const auto* nt=g.types.find(id);check(nt!=nullptr,"missing type");if(nt->kind==semantic_named_kind::record){
            check(nt->record_kind!=semantic_record_kind::union_type,"union execution not qualified");const auto bases=g.types.bases(id);const auto members=g.types.members(id);
            for(std::size_t i=0;i<bases.size();++i){const auto bt=g.types.named(bases[i].who);if(lc.get(bt).empty)continue;r.children.push_back({l.bases[i],lc.get(bt).size,1,build(bt,depth+1),static_cast<unsigned>(semantic_step_kind::base),i});}
            for(std::size_t i=0;i<members.size();++i){const auto& f=members[i];const auto v=g.types.construction(id,static_cast<std::uint32_t>(i));r.children.push_back({l.members[i],lc.get(f.type).size,1,build(f.type,depth+1),static_cast<unsigned>(semantic_step_kind::member),i});if(v.kind==V::zero)continue;
                if(v.kind==V::member_binding){r.bindings.push_back(declaration_chain(id,members,l,i));}
                else if(v.kind==V::object_binding){const auto who=identity_ref::from_raw(v.operand);const auto* o=g.objects.object(g.objects.find_object(who));check(o!=nullptr,"missing static backing object");r.bindings.push_back(make_binding({l.members[i],f.type},{address(who),o->type},true));}
                else {auto x=value(l.members[i],f.type,v);if(!pointer(f.type))r.stores.push_back(std::move(x));}
            }
            for(const auto& op:g.path_program(id)){const auto e=resolve(g,lc,t,semantic_endpoint_ref::path(op.path));if(op.value.kind==V::byte_array){auto b=g.copy_bytes(op);check(!b.empty()&&b.size()==op.value.operand&&b.size()<=lc.get(e.type).size,"invalid Header COPY_BYTES");store s;s.offset=e.offset;s.extent=b.size();s.bytes.assign(reinterpret_cast<const char*>(b.data()),b.size());r.stores.push_back(std::move(s));}else {auto x=value(e.offset,e.type,op.value);if(!pointer(e.type))r.stores.push_back(std::move(x));}}
            const auto rules=g.binding_program(id);std::uint32_t ordinal=0;for(const auto& b:rules){auto to=lower(g,lc,t,b.target_path);T source_root=t;U base=0;if(b.static_referent){const auto* o=g.objects.object(g.objects.find_object(b.static_referent));check(o!=nullptr,"missing static referent");source_root=o->type;base=address(b.static_referent);}auto from=lower(g,lc,source_root,b.referent_path);auto selector=dynamic_selector(t,b.target_path,to);const auto descriptor=graph_rule(std::move(to),std::move(from),false,bool(b.static_referent),0,base,std::move(selector));r.graph.push_back(descriptor);if(capture_provenance)out.provenance[descriptor]={id,ordinal,UINT32_MAX};++ordinal;}
        }}
        r.phases=static_cast<std::uint8_t>((!r.stores.empty()?1:0)|(!r.bindings.empty()?2:0)|(!r.graph.empty()?4:0)|(r.reference?8:0));
        for(auto descriptor:r.graph)if(out.graph[descriptor].dynamic)r.phases|=16;
        for(const auto& child:r.children)r.phases=static_cast<std::uint8_t>(r.phases|out.recipes[child.recipe].phases);
        std::erase_if(r.children,[&](const repeat& child){return !out.recipes[child.recipe].phases;});
        check(out.recipes.size()<UINT32_MAX,"recipe slot overflow");const auto slot=static_cast<std::uint32_t>(out.recipes.size());out.recipes.push_back(std::move(r));ids.emplace(t.value(),slot);return slot;
    }
public:
    explicit compiler(const header_compilation& m,bool diagnostic_provenance=false):g(m),lc(m.types),capture_provenance(diagnostic_provenance){}
    [[nodiscard]] std::span<const T> canonical_type_order() const noexcept {return canonical_types;}
    plan compile(){check(g.objects.pending_extern_count()==0,"unresolved extern");check(g.objects.object_count()<UINT32_MAX,"object count overflow");where.resize(g.objects.object_count()+1);
        // First place all objects in stable WHERE order. Forward absolute bindings are safe.
        for(std::uint32_t i=1;i<where.size();++i){const auto* o=g.objects.object(i);check(o!=nullptr,"object slot missing");const auto& l=lc.get(o->type);out.bytes=align(out.bytes,l.alignment);where[i]=out.bytes;out.bytes=add(out.bytes,l.size);}
        for(std::uint32_t i=1;i<where.size();++i)discover(g.objects.object(i)->type);
        for(std::size_t i=0;i<canonical_types.size();++i)discover(canonical_types[i]);
        for(T t:canonical_types){const auto& l=lc.get(t);out.bytes=align(out.bytes,l.alignment);canonical.at(t.value())=out.bytes;out.bytes=add(out.bytes,l.size);}
        for(T t:canonical_types)out.canonical_roots.push_back({canonical.at(t.value()),build(t)});
        for(std::uint32_t i=1;i<where.size();++i){const auto* o=g.objects.object(i);out.objects.push_back({where[i],build(o->type),!(o->state&semantic_objects::internal_static)});const auto v=g.objects.construction(i);if(v.kind!=V::zero){auto x=value(where[i],o->type,v);if(!pointer(o->type))out.object_defaults.push_back(std::move(x));}}
        for(const auto& w:g.objects.initializations()){const auto* o=g.objects.object(g.objects.find_object(w.target.object));check(o!=nullptr,"missing initialization object");auto e=lower(g,lc,o->type,w.target.member);if(e.address.dereferences.empty()){out.patch_order.push_back({false,out.patches.size()});out.patches.push_back(value(add(address(w.target.object),e.address.tail),e.type,w.value));}else{out.patch_order.push_back({true,out.dynamic_patches.size()});out.dynamic_patches.push_back({address(w.target.object),std::move(e.address),value(0,e.type,w.value)});}}
        if(!g.binding_object_priority.empty()){check(g.binding_object_priority.size()==out.objects.size(),"object priority size mismatch");out.object_priority=g.binding_object_priority;}
        const auto explicit_links=g.objects.explicit_links();
        auto emit=[&](const auto& b,std::uint32_t event){const auto* to=g.objects.object(g.objects.find_object(b.target.object));const auto* from=g.objects.object(g.objects.find_object(b.source.object));check(to&&from,"missing link object");auto target=lower(g,lc,to->type,b.target.member);auto selector=dynamic_selector(to->type,b.target.member,target);const auto descriptor=graph_rule(std::move(target),lower(g,lc,from->type,b.source.member),true,true,address(b.target.object),address(b.source.object),std::move(selector));out.links.push_back(descriptor);if(capture_provenance)out.provenance[descriptor]={{},0,event};};
        // Actual Project compilation always supplies binding_events. Empty event
        // tape is allowed only for manually constructed test/consumer graphs.
        if(g.binding_events.empty()){check(g.source_writes.empty()||explicit_links.empty(),"missing project binding order");for(const auto& b:explicit_links)emit(b,UINT32_MAX);}
        else{check(g.binding_events.size()==explicit_links.size(),"binding order size mismatch");for(auto event:g.binding_events){check(event<g.source_writes.size(),"binding event index");const auto slot=g.source_writes[event].link_slot;check(slot&&slot<=explicit_links.size(),"binding slot index");emit(explicit_links[slot-1],event);}}

        return std::move(out);
    }
};
}
