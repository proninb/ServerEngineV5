/* Shared Header/Source object domain and typed paths. Fresh PUBLISH only. */
#pragma once
#include "prepared_types.hpp"
namespace cw::server {
enum class semantic_step_kind : std::uint8_t {member=1,array_index=2,base=3,dereference=4};
struct semantic_step final {std::uint64_t value=0;semantic_step_kind kind=semantic_step_kind::member;std::uint8_t reserved[7]{};friend constexpr bool operator==(const semantic_step&,const semantic_step&) noexcept=default;};
struct semantic_path final {semantic_range steps;semantic_type_ref root,value;};
class semantic_endpoint_ref final {
public:
    constexpr semantic_endpoint_ref() noexcept=default;
    static constexpr semantic_endpoint_ref member(std::uint32_t i) noexcept{return i<=0x3fffffffu?semantic_endpoint_ref(i):semantic_endpoint_ref{};}
    static constexpr semantic_endpoint_ref path(std::uint32_t i) noexcept{return i&&i<=0x3fffffffu?semantic_endpoint_ref(0x40000000u|i):semantic_endpoint_ref{};}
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
static_assert(sizeof(semantic_step)==16&&sizeof(semantic_path)==16&&sizeof(semantic_endpoint)==8&&sizeof(semantic_object)==12&&sizeof(semantic_initialization)==24);
class semantic_objects final {
public:
    static constexpr std::uint32_t explicit_initial=0x40000000u,internal_static=0x80000000u;
    semantic_objects(const prepared_types& types,const identity_space& identities):types(types),identities(identities){}
    semantic_objects(const semantic_objects&)=delete;
    semantic_objects& operator=(const semantic_objects&)=delete;
    // Slots are stable insertion order; zero is invalid. State carries sparse initial slot.
    [[nodiscard]] server_status add_object(identity_ref,semantic_type_ref,std::uint32_t flags,semantic_value,std::uint32_t& slot) noexcept;
    [[nodiscard]] std::uint32_t find_object(identity_ref) const noexcept;
    [[nodiscard]] const semantic_object* object(std::uint32_t slot) const noexcept;
    [[nodiscard]] semantic_value construction(std::uint32_t slot) const noexcept;
    // Steps use normalized zero-based array offsets, NOT cw::index logical indices.
    // Input spans are caller-owned scratch and must not alias steps stored here.
    [[nodiscard]] server_status intern_path(semantic_type_ref,std::span<const semantic_step>,std::uint32_t& slot,semantic_type_ref& value) noexcept;
    [[nodiscard]] bool resolve_path(semantic_type_ref,std::span<const semantic_step>,semantic_type_ref&) const noexcept;
    [[nodiscard]] const semantic_path* path(std::uint32_t slot) const noexcept;
    [[nodiscard]] std::span<const semantic_step> steps(std::uint32_t slot) const noexcept;
    [[nodiscard]] bool endpoint_type(semantic_endpoint,semantic_type_ref&) const noexcept;
    // Producer supplies an already type-compatible value (V4 add_resolved_initialization contract).
    // Also checks endpoint existence, shape and encoding. No implicit reference binding.
    [[nodiscard]] server_status initialize(semantic_endpoint,semantic_value,bool& replaced) noexcept;
    [[nodiscard]] std::span<const semantic_initialization> initializations() const noexcept{return writes;}
    [[nodiscard]] std::size_t object_count() const noexcept{return objects.size();}
    [[nodiscard]] std::size_t path_count() const noexcept{return paths.size();}
    [[nodiscard]] std::size_t storage_bytes() const noexcept;
private:
    struct index_slot {std::uint32_t fingerprint=0,slot=0;};
    const prepared_types& types;const identity_space& identities;
    std::vector<std::uint32_t> locations;
    std::vector<semantic_object> objects;
    std::vector<semantic_value> defaults;
    std::vector<semantic_path> paths;
    std::vector<semantic_step> path_steps;
    std::vector<index_slot> path_index,write_index;
    std::vector<semantic_initialization> writes;
    [[nodiscard]] bool scalar_target(semantic_type_ref) const noexcept;
};
}
