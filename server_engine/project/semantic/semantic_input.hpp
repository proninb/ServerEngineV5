/* Lazy canonical-name boundary. The parser owns declaration/WHO decisions. */
#pragma once
#include "identity.hpp"
#include "../frontend/frontend_contextual.hpp"
#include <chrono>
#include <array>
#include <cstring>
namespace cw::server {
// Diagnostic-only systematic samples, not exact accumulated CPU time.
// A prime stride avoids simple periodic alignment with common token patterns.
struct header_sample_counter final {std::uint64_t calls=0,samples=0,ns=0;};
class header_sample_clock final {
    using clock=std::chrono::steady_clock;
    header_sample_counter* sample=nullptr;
    clock::time_point start{};
public:
    explicit header_sample_clock(header_sample_counter* counter) noexcept {
        if(counter && (++counter->calls % 127u)==1u){sample=counter;++sample->samples;start=clock::now();}
    }
    ~header_sample_clock(){if(sample)sample->ns+=static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(clock::now()-start).count());}
};
struct header_input_profile final {header_sample_counter cursor,identifier;std::uint64_t identifier_hits=0,identifier_misses=0;};
struct canonical_token final {
    frontend_semantic_token source;
    string_id identifier; // effective spelling; raw spelling and range retained
};
class semantic_token_input final {
public:
    semantic_token_input(const project_configuration& cfg,const frontend_physical& physical,
        const frontend_contextual& contextual,const frontend_root& root,string_table& strings,header_input_profile* metrics=nullptr) noexcept
        : cursor(cfg,physical,contextual,root),strings(strings),profile(metrics){}
    void configure_reuse(void* context,frontend_token_cursor::reuse_callback callback) noexcept {cursor.configure_reuse(context,callback);}
    // Only Source dispatch calls this, on an object/type name collision.
    // A cursor copy borrows immutable spans; never intern or execute callbacks.
    [[nodiscard]] server_status peek_source_kind(token_kind& kind) const noexcept {
        kind=token_kind::invalid;if(!succeeded(status))return status;
        auto copy=cursor;copy.configure_reuse(nullptr,nullptr);frontend_semantic_token next{};
        if(copy.next(next)){kind=next.physical.kind;return server_status::success;}
        return copy.valid()?server_status::success:server_status::project_artifact_invalid;
    }
    // EOF: success with invalid kind. Failure is sticky. No speculative WHO.
    [[nodiscard]] server_status next(canonical_token& out) noexcept {
        out.identifier={};
        if(!succeeded(status)){out={};return status;}
        bool read;
        {header_sample_clock clock(profile?&profile->cursor:nullptr);read=cursor.next(out.source);}
        if(!read) {
            out={};if(!cursor.valid())status=succeeded(cursor.reuse_status())?server_status::project_artifact_invalid:cursor.reuse_status();
            return status;
        }
        if(out.source.physical.kind==token_kind::identifier) {
            header_sample_clock clock(profile?&profile->identifier:nullptr);
            // Borrowed effective spelling lives in the immutable Project/config.
            // The tiny index only chooses a candidate; full byte equality is mandatory.
            const auto spelling=out.source.identifier;
            auto& entry=identifiers[cache_slot(spelling)];
            if(entry.id&&entry.spelling.size()==spelling.size()&&(entry.spelling.data()==spelling.data()||entry.spelling==spelling)){out.identifier=entry.id;if(profile)++profile->identifier_hits;}
            else {if(profile)++profile->identifier_misses;status=strings.intern(spelling,out.identifier);
                if(succeeded(status))entry={spelling,out.identifier};}
            if(!succeeded(status))out={};
        }
        return status;
    }
private:
    static constexpr std::size_t cache_size=2048;
    struct cached_identifier {std::string_view spelling;string_id id;};
    // Root-local, bounded storage; no canonical spelling or WHO is duplicated.
    std::array<cached_identifier,cache_size> identifiers{};
    static std::size_t cache_slot(std::string_view s) noexcept {
        std::uint32_t first=0,last=0;
        if(s.size()>=4){std::memcpy(&first,s.data(),4);std::memcpy(&last,s.data()+s.size()-4,4);}
        else if(!s.empty())std::memcpy(&first,s.data(),s.size());
        auto h=first^(last*0x9e3779b9u)^(static_cast<std::uint32_t>(s.size())*0x85ebca6bu);
        h^=h>>16;h*=0x7feb352du;h^=h>>15;
        return h&(cache_size-1);
    }
    frontend_token_cursor cursor;
    string_table& strings;
    header_input_profile* profile;
    server_status status=server_status::success;
};
}
