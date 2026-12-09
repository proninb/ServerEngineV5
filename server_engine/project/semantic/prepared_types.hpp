/* Header semantic destination: append-only named/derived types and sparse
 * construction programs. No object Graph, parser, ABI layout or persistence. */
#pragma once
#include "identity.hpp"
#include <span>
#include <vector>
namespace cw::server {
enum class semantic_intrinsic : std::uint8_t { none, void_type, bool_type, char_type, signed_char, unsigned_char, wchar_type, char8_type, char16_type, char32_type, signed_short, unsigned_short, signed_int, unsigned_int, signed_long, unsigned_long, signed_long_long, unsigned_long_long, float_type, double_type, long_double_type, nullptr_type };
enum class semantic_type_kind : std::uint8_t { invalid, intrinsic, named, derived };
enum class semantic_derived_kind : std::uint8_t { const_qualified, volatile_qualified, pointer, lvalue_reference, rvalue_reference, bounded_array, unbounded_array };
class prepared_types;
class semantic_type_ref final {
public:
    constexpr semantic_type_ref() noexcept = default;
    [[nodiscard]] constexpr std::uint32_t value() const noexcept {return packed;}
    [[nodiscard]] constexpr std::uint32_t payload() const noexcept {return packed&0x3fffffffu;}
    [[nodiscard]] constexpr semantic_type_kind kind() const noexcept {return static_cast<semantic_type_kind>(packed>>30);}
    [[nodiscard]] constexpr explicit operator bool() const noexcept {return kind()!=semantic_type_kind::invalid && payload()!=0;}
    friend constexpr bool operator==(semantic_type_ref,semantic_type_ref) noexcept=default;
private:
    explicit constexpr semantic_type_ref(semantic_type_kind k,std::uint32_t p) noexcept:packed((static_cast<std::uint32_t>(k)<<30)|p){}
    std::uint32_t packed=0;
    friend class prepared_types;
};
struct semantic_derived final {std::uint64_t extent; semantic_type_ref child; semantic_derived_kind kind; std::uint8_t reserved[3]{};};
enum class semantic_record_kind : std::uint8_t {structure=1, class_type=2, union_type=3};
enum class semantic_named_kind : std::uint8_t {record=1, intrinsic_alias=2, enumeration=3, nominal_scalar=4};
enum class semantic_access : std::uint8_t {public_access=1, protected_access=2, private_access=3};
enum class semantic_value_kind : std::uint32_t {zero, signed_integer, unsigned_integer, real, member_binding, object_binding, unsupported, byte_patch, byte_array};
struct semantic_value final {
    std::uint32_t low=0,high=0,operand=0;semantic_value_kind kind=semantic_value_kind::zero;
    [[nodiscard]] constexpr std::uint64_t bits() const noexcept{return std::uint64_t{low}|(std::uint64_t{high}<<32);}
    [[nodiscard]] static constexpr semantic_value constant(semantic_value_kind k,std::uint64_t b) noexcept{return {static_cast<std::uint32_t>(b),static_cast<std::uint32_t>(b>>32),0,k};}
    friend constexpr bool operator==(semantic_value,semantic_value) noexcept=default;
};
struct semantic_member final {string_id name;semantic_type_ref type;semantic_access access=semantic_access::public_access;std::uint8_t origin[3]{};};
struct semantic_base final {identity_ref who;semantic_access access=semantic_access::public_access;std::uint8_t flags=0;std::uint16_t reserved=0;};
struct semantic_range final {std::uint32_t begin=0,count=0;};
struct semantic_instruction final {std::uint32_t member;semantic_value value;}; // zero-based local target; member_binding operand is one-based.
struct semantic_named_type final {
    identity_ref who;semantic_range members,bases,program;
    semantic_named_kind kind=semantic_named_kind::record;
    semantic_record_kind record_kind=semantic_record_kind::structure;
    semantic_intrinsic storage=semantic_intrinsic::none;
    bool defined=false,polymorphic=false;
    std::uint8_t enum_flags=0; // scoped=1, fixed=2, body=4
    std::uint16_t index_member=0; // one-based indexed array, zero absent
};
static_assert(sizeof(semantic_type_ref)==4 && sizeof(semantic_derived)==16 && sizeof(semantic_member)==12 && sizeof(semantic_base)==8 && sizeof(semantic_value)==16 && sizeof(semantic_instruction)==20);
// Ordered single writer. Read spans/pointers are invalidated by any mutation.
// All descriptors are Project-local. No freeze of the type domain after Header:
// Source can append newly instantiated specializations. Existing definitions do not change.
class prepared_types final {
public:
    prepared_types(const string_table& names,const identity_space& who):names(names),who(who){}
    prepared_types(const prepared_types&)=delete;
    prepared_types& operator=(const prepared_types&)=delete;
    [[nodiscard]] static semantic_type_ref intrinsic(semantic_intrinsic) noexcept;
    [[nodiscard]] semantic_type_ref named(identity_ref) const noexcept;
    [[nodiscard]] bool contains(semantic_type_ref) const noexcept;
    [[nodiscard]] const semantic_named_type* find(identity_ref) const noexcept;
    [[nodiscard]] const semantic_derived* derived(semantic_type_ref) const noexcept;
    [[nodiscard]] std::span<const semantic_member> members(identity_ref) const noexcept;
    [[nodiscard]] std::span<const semantic_base> bases(identity_ref) const noexcept;
    [[nodiscard]] std::span<const semantic_instruction> program(identity_ref) const noexcept;
    [[nodiscard]] semantic_value construction(identity_ref,std::uint32_t local) const noexcept;
    [[nodiscard]] std::uint32_t find_member(identity_ref,string_id) const noexcept;
    // Borrowed descriptor from find(); no mutation between lookup and use.
    [[nodiscard]] const semantic_member* lookup_member(const semantic_named_type&,string_id,std::uint32_t& local) const noexcept;
    [[nodiscard]] std::span<const semantic_base> bases(const semantic_named_type&) const noexcept;
    static constexpr std::uint32_t no_member=0xffffffffu;
    [[nodiscard]] server_status declare_record(identity_ref,semantic_record_kind) noexcept;
    [[nodiscard]] server_status define_scalar(identity_ref,semantic_intrinsic,bool nominal) noexcept;
    // Checked producer boundary, not the full V4 grammar validator.
    [[nodiscard]] server_status derive(semantic_type_ref,semantic_derived_kind,std::uint64_t,semantic_type_ref&) noexcept;
    [[nodiscard]] server_status define_record(identity_ref,semantic_record_kind,std::span<const semantic_member>,std::span<const semantic_value>,std::span<const semantic_base>,bool declares_virtual=false,std::uint16_t index_member=0) noexcept;
    [[nodiscard]] server_status define_enum(identity_ref,semantic_intrinsic,bool scoped,bool fixed,bool body,std::span<const semantic_member>,std::span<const semantic_value>) noexcept;
    [[nodiscard]] std::span<const identity_ref> enum_types() const noexcept{return enums;}
    // Returns the enum WHO separately from the normalized numeric value.
    [[nodiscard]] bool enum_constant(identity_ref scope,string_id name,bool qualified,identity_ref& owner,semantic_value& value) const noexcept;
    [[nodiscard]] bool normalize_enum_constant(semantic_type_ref target,identity_ref owner,semantic_value value) const noexcept;
    [[nodiscard]] std::size_t size() const noexcept{return records.size();}
    [[nodiscard]] std::size_t derived_count() const noexcept{return expressions.size();}
    [[nodiscard]] std::size_t program_count() const noexcept{return instructions.size();}
    [[nodiscard]] std::size_t member_count() const noexcept{return fields.size();}
    [[nodiscard]] std::size_t storage_bytes() const noexcept;
private:
    struct derived_slot {std::uint32_t fingerprint=0,slot=0;};
    struct member_slot {std::uint32_t name=0,local=0;};
    [[nodiscard]] server_status append_type(semantic_named_type) noexcept;
    [[nodiscard]] static std::uint64_t hash(semantic_type_ref,semantic_derived_kind,std::uint64_t) noexcept;
    [[nodiscard]] bool grow_derived_index() noexcept;
    [[nodiscard]] std::uint32_t record_slot(identity_ref) const noexcept;
    const string_table& names;const identity_space& who;
    std::vector<std::uint32_t> locations;
    std::vector<semantic_named_type> records;
    std::vector<identity_ref> enums;
    struct enum_scope_link {identity_ref who;std::uint32_t next=0;};
    std::vector<std::uint32_t> enum_scope_heads; // one-based links by parent WHO slot
    std::vector<enum_scope_link> enum_scope_links;
    std::vector<semantic_member> fields;
    std::vector<semantic_base> parents;
    std::vector<semantic_instruction> instructions;
    std::vector<member_slot> member_index; // sorted per type, aligned to field ranges; no per-type heap map
    std::vector<semantic_derived> expressions;
    std::vector<derived_slot> derived_index;
};
}
