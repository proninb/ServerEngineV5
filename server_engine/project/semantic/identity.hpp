/* Semantic WHO only: (parent, canonical name, kind), no Graph WHERE. */
#pragma once
#include "../string/string_table.hpp"
#include <cstddef>
#include <cstdint>
#include <vector>
namespace cw::server {
enum class identity_kind : std::uint8_t {root=0,namespace_scope=1,type=2,object=3};
class identity_space;
class identity_ref final {
public:
    constexpr identity_ref() noexcept = default;
    static constexpr std::uint32_t kind_shift=30,slot_mask=0x3fffffffu,maximum_slot=slot_mask;
    [[nodiscard]] static constexpr identity_ref from_raw(std::uint32_t value) noexcept {return (value&slot_mask)?identity_ref{value}:identity_ref{};}
    [[nodiscard]] constexpr std::uint32_t value() const noexcept{return packed;}
    [[nodiscard]] constexpr std::uint32_t slot() const noexcept{return packed&slot_mask;}
    [[nodiscard]] constexpr identity_kind kind() const noexcept{return static_cast<identity_kind>(packed>>kind_shift);}
    [[nodiscard]] constexpr bool valid() const noexcept{return slot()!=0;}
    [[nodiscard]] explicit constexpr operator bool() const noexcept{return valid();}
    friend constexpr bool operator==(identity_ref,identity_ref) noexcept=default;
private:
    explicit constexpr identity_ref(std::uint32_t value) noexcept:packed(value){}
    [[nodiscard]] static constexpr identity_ref make(std::uint32_t slot,identity_kind kind) noexcept {
        return slot && slot<=maximum_slot?identity_ref{slot|(static_cast<std::uint32_t>(kind)<<kind_shift)}:identity_ref{};
    }
    std::uint32_t packed=0;
    friend class identity_space;
};
struct identity_record final {identity_ref parent;string_id name;};
static_assert(sizeof(identity_ref)==4 && sizeof(identity_record)==8);
class identity_space final {
public:
    explicit identity_space(const string_table& strings) noexcept:strings(strings){}
    identity_space(const identity_space&)=delete;
    identity_space& operator=(const identity_space&)=delete;
    [[nodiscard]] identity_ref root() const noexcept{return identity_ref::make(1,identity_kind::root);}
    [[nodiscard]] server_status resolve(identity_ref,string_id,identity_kind,identity_ref&) noexcept;
    [[nodiscard]] identity_ref find(identity_ref,string_id,identity_kind) const noexcept;
    [[nodiscard]] bool contains(identity_ref) const noexcept;
    [[nodiscard]] bool record(identity_ref,identity_record&) const noexcept;
    [[nodiscard]] identity_ref at_slot(std::uint32_t) const noexcept;
    [[nodiscard]] std::size_t size() const noexcept{return records.size()+1;}
    [[nodiscard]] std::size_t storage_bytes() const noexcept;
private:
    struct identity_slot {std::uint32_t fingerprint=0;identity_ref id;};
    static_assert(sizeof(identity_slot)==8);
    struct probe_result {identity_ref id;std::size_t position;};
    [[nodiscard]] static std::uint64_t hash_key(identity_ref,string_id,identity_kind) noexcept;
    [[nodiscard]] probe_result probe(identity_ref,string_id,identity_kind,std::uint64_t) const noexcept;
    [[nodiscard]] bool grow_index() noexcept;
    const string_table& strings;
    std::vector<identity_record> records;
    std::vector<identity_kind> kinds;
    std::vector<identity_slot> index;
};
}
