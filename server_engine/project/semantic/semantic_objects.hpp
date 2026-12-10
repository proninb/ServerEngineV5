/* Shared Header/Source object domain and typed paths. Fresh PUBLISH only. */
#pragma once
#include "prepared_types.hpp"
#include <unordered_set>
namespace cw::server {
enum class semantic_step_kind : std::uint8_t {member=1,array_index=2,base=3,dereference=4};
struct semantic_step final {std::uint64_t value=0;semantic_step_kind kind=semantic_step_kind::member;std::uint8_t reserved[7]{};friend constexpr bool operator==(const semantic_step&,const semantic_step&) noexcept=default;};
// steps is a range of packed 32-bit words, not a count of decoded selectors.
struct semantic_path final {semantic_range steps;semantic_type_ref root,value;};
enum class semantic_program_mode : std::uint8_t { direct, selective };
class semantic_endpoint_ref final {
public:
    constexpr semantic_endpoint_ref() noexcept=default;
    static constexpr semantic_endpoint_ref member(std::uint32_t i) noexcept{return i<=0x3fffffffu?semantic_endpoint_ref(i):semantic_endpoint_ref{};}
    static constexpr semantic_endpoint_ref path(std::uint32_t i) noexcept{return i&&i<=0x3fffffffu?semantic_endpoint_ref(0x40000000u|i):semantic_endpoint_ref{};}
    // Two 15-bit selectors: 2 kind bits and 13 value bits each.
    // Only type-owned programs use this tag; canonical object keys do not.
    static constexpr semantic_endpoint_ref pair(semantic_step a,semantic_step b) noexcept {
        const auto pack=[](semantic_step x)->std::uint32_t{
            const auto k=static_cast<std::uint32_t>(x.kind);
            if(k<1||k>4||x.value>8191)return 0xffffffffu;
            for(auto v:x.reserved)if(v)return 0xffffffffu;
            return ((k-1)<<13)|static_cast<std::uint32_t>(x.value);
        };
        const auto first=pack(a),second=pack(b);
        if(first==0xffffffffu||second==0xffffffffu)return {};
        return semantic_endpoint_ref(0x80000000u|(first<<15)|second);
    }
    constexpr bool is_pair() const noexcept{return (raw>>30)==2;}
    constexpr bool is_member() const noexcept{return (raw>>30)==0;}
    constexpr semantic_step pair_step(std::size_t i) const noexcept {
        const auto word=(payload()>>(i==0?15:0))&0x7fffu;
        return {word&8191u,static_cast<semantic_step_kind>((word>>13)+1),{}};
    }
    constexpr explicit operator bool() const noexcept{return raw!=0xffffffffu;}
    constexpr bool is_path() const noexcept{return (raw>>30)==1;}
    constexpr std::uint32_t value() const noexcept{return raw;}
    constexpr std::uint32_t payload() const noexcept{return raw&0x3fffffffu;}
    friend constexpr bool operator==(semantic_endpoint_ref,semantic_endpoint_ref) noexcept=default;
private:
    constexpr explicit semantic_endpoint_ref(std::uint32_t v) noexcept:raw(v){}
    std::uint32_t raw=0xffffffffu;
};
struct semantic_endpoint final {identity_ref object;semantic_endpoint_ref member;friend constexpr bool operator==(semantic_endpoint,semantic_endpoint) noexcept=default;};
struct semantic_object final {identity_ref who;semantic_type_ref type;std::uint32_t state=0;};
struct semantic_initialization final {semantic_endpoint target;semantic_value value;};
struct semantic_link_override final {semantic_endpoint source,target;};
static_assert(sizeof(semantic_link_override)==16);
static_assert(sizeof(semantic_step)==16&&sizeof(semantic_path)==16&&sizeof(semantic_endpoint)==8&&sizeof(semantic_object)==12&&sizeof(semantic_initialization)==24);
class semantic_objects final {
public:
    static constexpr std::uint32_t explicit_initial=0x40000000u,internal_static=0x80000000u;
    semantic_objects(const prepared_types& types,const identity_space& identities,semantic_program_mode mode=semantic_program_mode::direct):types(types),identities(identities),program_mode(mode){}
    semantic_objects(const semantic_objects&)=delete;
    semantic_objects& operator=(const semantic_objects&)=delete;
    // Slots are stable insertion order; zero is invalid. State carries sparse initial slot.
    [[nodiscard]] server_status add_object(identity_ref,semantic_type_ref,std::uint32_t flags,semantic_value,std::uint32_t& slot) noexcept;
    // Complete only a privately tracked provisional extern, in-place.
    [[nodiscard]] server_status declare_extern_object(identity_ref,semantic_type_ref,std::uint32_t& slot,bool& created) noexcept;
    [[nodiscard]] server_status complete_extern_object(identity_ref,semantic_type_ref,std::uint32_t flags,semantic_value,std::uint32_t& slot) noexcept;
    [[nodiscard]] std::size_t pending_extern_count() const noexcept{return pending_externs.size();}
    [[nodiscard]] std::uint32_t find_object(identity_ref) const noexcept;
    [[nodiscard]] const semantic_object* object(std::uint32_t slot) const noexcept;
    [[nodiscard]] semantic_value construction(std::uint32_t slot) const noexcept;
    // Steps use normalized zero-based array offsets, NOT cw::index logical indices.
    // Input spans are caller-owned scratch and must not alias steps stored here.
    [[nodiscard]] server_status intern_path(semantic_type_ref,std::span<const semantic_step>,std::uint32_t& slot,semantic_type_ref& value) noexcept;
    // Trusted semantic producer: root + normalized steps + already validated leaf.
    // Only for a fresh candidate G; on failure discard the candidate. No path walk.
    // Input spans must not alias the arena. Existing canonical key must agree on leaf.
    [[nodiscard]] server_status intern_resolved_path(semantic_type_ref,std::span<const semantic_step>,semantic_type_ref,std::uint32_t& slot) noexcept;
    [[nodiscard]] bool resolve_path(semantic_type_ref,std::span<const semantic_step>,semantic_type_ref&) const noexcept;
    [[nodiscard]] const semantic_path* path(std::uint32_t slot) const noexcept;
    // Cold decoding (audits/consumers); hot emission does not allocate a decoded copy.
    [[nodiscard]] std::vector<semantic_step> steps(std::uint32_t slot) const;
    // Allocation-free consumer cursor; offset counts packed words. Start at 0.
    [[nodiscard]] bool next_step(std::uint32_t slot,std::size_t& offset,semantic_step& out) const noexcept;
    // Type-owned paths have no global identity requirement. The same arena also
    // serves canonical object endpoints; program paths never enter that index.
    [[nodiscard]] server_status append_program_path(semantic_type_ref,std::span<const semantic_step>,semantic_type_ref,std::uint32_t& slot) noexcept;
    // Trusted caller already computed selector_hash for these exact steps.
    // Hash only selects a sharing candidate; equality is always exact.
    [[nodiscard]] server_status append_program_path_hashed(semantic_type_ref,std::span<const semantic_step>,semantic_type_ref,std::uint64_t selector_hash,std::uint32_t& slot) noexcept;
    // Trusted construction producer has already matched the complete typed
    // program. Share immutable packed selector range, not the owner's root or
    // canonical endpoint identity. Source path must remain immutable.
    [[nodiscard]] server_status reuse_construction_path(semantic_type_ref root,std::uint32_t source,semantic_type_ref leaf,std::uint32_t& slot) noexcept;
    [[nodiscard]] server_status program_endpoint(semantic_type_ref,std::span<const semantic_step>,semantic_type_ref,semantic_endpoint_ref&) noexcept;
    [[nodiscard]] bool path_matches(std::uint32_t,std::span<const semantic_step>) const noexcept;
    [[nodiscard]] static std::uint64_t selector_hash(std::span<const semantic_step>) noexcept;
    [[nodiscard]] std::uint64_t selector_hash(std::uint32_t slot) const noexcept;
    [[nodiscard]] std::size_t canonical_path_count() const noexcept{return canonical_count;}
    [[nodiscard]] std::size_t packed_word_count() const noexcept{return path_words.size();}
    [[nodiscard]] std::uint64_t inline_count() const noexcept{return inline_endpoints;}
    [[nodiscard]] std::uint64_t inline_pair_count() const noexcept{return inline_pairs;}
    [[nodiscard]] std::uint64_t sharing_hits() const noexcept{return shared_paths;}
    [[nodiscard]] std::uint64_t program_requests() const noexcept{return program_paths;}
    void finish_programs() noexcept {std::vector<path_slot>().swap(program_cache);}

    [[nodiscard]] bool endpoint_type(semantic_endpoint,semantic_type_ref&) const noexcept;
    // Producer supplies an already type-compatible value (V4 add_resolved_initialization contract).
    // Also checks endpoint existence, shape and encoding. No implicit reference binding.
    [[nodiscard]] server_status initialize(semantic_endpoint,semantic_value,bool& replaced) noexcept;
    // Explicit Source override only. Caller validates typed compatibility;
    // no materialization of implicit Header bindings. Stable 1-based slots.
    [[nodiscard]] server_status bind(semantic_endpoint source,semantic_endpoint target,std::uint32_t& slot,bool& replaced,semantic_endpoint* previous=nullptr) noexcept;
    [[nodiscard]] std::uint32_t link_at(semantic_endpoint target) const noexcept;
    [[nodiscard]] const semantic_initialization* initialization_at(semantic_endpoint target) const noexcept;
    [[nodiscard]] std::span<const semantic_link_override> explicit_links() const noexcept{return links;}
    [[nodiscard]] std::span<const semantic_initialization> initializations() const noexcept{return writes;}
    [[nodiscard]] std::size_t object_count() const noexcept{return objects.size();}
    [[nodiscard]] std::size_t path_count() const noexcept{return paths.size();}
    [[nodiscard]] std::size_t storage_bytes() const noexcept;
private:
    struct index_slot {std::uint32_t fingerprint=0,slot=0;};
    struct path_slot {std::uint64_t hash=0;std::uint32_t slot=0;};
    const prepared_types& types;const identity_space& identities;
    semantic_program_mode program_mode;
    std::size_t canonical_count=0;
    std::uint64_t inline_endpoints=0,inline_pairs=0,shared_paths=0,program_paths=0;
    std::vector<std::uint32_t> locations;
    std::vector<semantic_object> objects;
    std::unordered_set<std::uint32_t> pending_externs; // provisional slots only
    std::vector<semantic_value> defaults;
    std::vector<semantic_path> paths;
    std::vector<std::uint32_t> path_words;
    std::vector<path_slot> path_index,program_cache;
    std::vector<index_slot> write_index;
    std::vector<semantic_initialization> writes;
    std::vector<index_slot> link_index;
    std::vector<semantic_link_override> links;
    [[nodiscard]] server_status intern_path_impl(semantic_type_ref,std::span<const semantic_step>,semantic_type_ref,std::uint32_t&,semantic_type_ref&) noexcept;
    [[nodiscard]] server_status append_path(semantic_type_ref,std::span<const semantic_step>,semantic_type_ref,std::uint32_t&) noexcept;
    [[nodiscard]] std::span<const std::uint32_t> words(std::uint32_t) const noexcept;
    [[nodiscard]] bool scalar_target(semantic_type_ref) const noexcept;
};
}
