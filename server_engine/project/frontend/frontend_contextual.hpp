/* Operation-local frontend projection. All raw words and text remain in the
 * physical frontend and Project snapshots. Keep those owners alive and frozen
 * until all semantic consumers have finished. No V4 runtime or second catalog. */
#pragma once
#include "frontend_physical.hpp"
#include <span>
#include <string_view>
#include <vector>
namespace cw::server {
struct frontend_occurrence final {
    file_id file;
    std::uint32_t parent=no_project_node; // occurrence index, not physical file ID
    source_range include_site{};
    std::uint32_t first_event=no_project_node, end_event=no_project_node;
};
// Ordered PP boundary tape. Only Header occurrences participate. The existing
// run/occurrence catalog is the authority for the already evaluated once state.
enum class frontend_reuse_kind : std::uint8_t {begin,end,include,macro_write};
struct frontend_reuse_event final {
    std::uint32_t run,occurrence,value;
    frontend_reuse_kind kind;
};
struct frontend_token_run final {
    std::uint32_t occurrence, begin, end, source_base;
    std::uint32_t substitution=no_project_node; // single raw token if set
};
struct frontend_substitution final {
    std::string_view spelling; // borrowed from immutable source/configuration
    file_id definition_file; // zero for configured predefine
    source_range definition;
};
struct frontend_root final {
    file_id file;
    std::uint32_t first_run, run_count, first_occurrence, occurrence_count;
};
struct frontend_contextual_metrics final {
    std::uint64_t active_includes=0, unique_edges=0, replaced=0, elided=0, runs=0;
    double header_ms=0, source_ms=0, total_ms=0;
};
class frontend_contextual final {
public:
    [[nodiscard]] std::span<const frontend_root> roots() const noexcept {return root_list;}
    [[nodiscard]] std::span<const frontend_occurrence> occurrences() const noexcept {return occurrence_list;}
    [[nodiscard]] std::span<const frontend_token_run> runs() const noexcept {return run_list;}
    [[nodiscard]] std::span<const frontend_substitution> substitutions() const noexcept {return substitution_list;}
    [[nodiscard]] std::span<const frontend_reuse_event> reuse_events() const noexcept {return event_list;}
    [[nodiscard]] const frontend_contextual_metrics& metrics() const noexcept {return profile;}
private:
    std::vector<frontend_root> root_list;
    std::vector<frontend_occurrence> occurrence_list;
    std::vector<frontend_token_run> run_list;
    std::vector<frontend_substitution> substitution_list;
    std::vector<frontend_reuse_event> event_list;
    frontend_contextual_metrics profile;
    friend class contextual_builder;
};
// One-shot successful publication, in Header then Source root order. Failed
// preparation leaves output and Project dependency edges unchanged.
[[nodiscard]] server_status prepare_frontend_contextual(project_configuration&,const frontend_physical&,operation_id,diagnostic_collection&,frontend_contextual&);
struct frontend_semantic_token final {
    file_id file;
    std::uint32_t occurrence=no_project_node;
    physical_token physical;
    std::string_view spelling; // raw spelling (including for macro replacements)
    std::string_view identifier; // effective spelling for identifier tokens
};
// Sequential cursor over a root projection; no allocations, no token copies
// except the current decoded token. false means end; malformed is explicit.
class frontend_token_cursor final {
public:
    frontend_token_cursor(const project_configuration&,const frontend_physical&,const frontend_contextual&,const frontend_root&) noexcept;
    [[nodiscard]] bool next(frontend_semantic_token& out) noexcept {
        // Run entry, contextual events, substitution and EOF stay on the checked slow path.
        if(!good||!started||word>=run_end||substituted)return next_slow(out);
        physical_token t;
        if(!decode_physical_token(run_words,word,base,t)||t.offset>run_bytes.size()||t.length>run_bytes.size()-t.offset){good=false;out={};return false;}
        const auto raw=run_bytes.substr(t.offset,t.length);
        out={run_file,run_occurrence,t,raw,t.kind==token_kind::identifier?raw:std::string_view{}};
        return true;
    }
    [[nodiscard]] bool valid() const noexcept {return good;}
    using reuse_callback=server_status(*)(void*,const frontend_reuse_event&,bool&) noexcept;
    void configure_reuse(void* context,reuse_callback callback) noexcept {reuse_context=context;reuse=callback;}
    [[nodiscard]] server_status reuse_status() const noexcept {return event_status;}
private:
    const project_configuration& cfg;
    const frontend_physical& physical;
    const frontend_contextual& contextual;
    std::size_t run=0, stop=0, word=0;
    std::uint32_t base=0;
    // Borrow only the current immutable run. Catalog and snapshot lookup occur
    // at run entry, not for every token. No new token stream or allocation.
    std::span<const std::uint32_t> run_words;
    std::string_view run_bytes,run_replacement;
    file_id run_file;
    std::uint32_t run_occurrence=no_project_node;
    std::size_t run_end=0;
    bool substituted=false;
    bool started=false,good=true;
    std::size_t event=0,event_stop=0;
    void* reuse_context=nullptr;
    reuse_callback reuse=nullptr;
    server_status event_status=server_status::success;
    bool dispatch_events() noexcept;
    [[nodiscard]] bool next_slow(frontend_semantic_token&) noexcept;
};
}
