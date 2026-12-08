/* Fresh-PUBLISH physical closure. Raw bytes belong only to Project configuration;
 * lexical slots use the same file_id, never an independent catalog. */
#pragma once
#include "../project_configuration.hpp"
#include "lexer.hpp"
#include "source_range.hpp"
#include <deque>
#include <vector>
namespace cw::server {
enum class frontend_file_state : std::uint8_t { none, ready, missing, io_error, lexical_error, invalid };
struct frontend_include final {
    file_id target;
    source_range locator;
    frontend_file_state state=frontend_file_state::invalid;
};
struct frontend_file final {
    frontend_file_state state=frontend_file_state::none;
    lexical_stream tokens;
    lexical_error error;
    std::vector<frontend_include> includes;
};
struct frontend_physical_metrics final {
    std::uint64_t reads=0, source_bytes=0, tokens=0, words=0, token_storage_bytes=0, include_candidates=0, include_files=0;
    double acquisition_ms=0, discovery_ms=0, total_ms=0;
};
class frontend_physical final {
public:
    [[nodiscard]] const frontend_file* find(file_id id) const noexcept {
        return id&&id.value()<=slots.size()&&slots[id.value()-1].state!=frontend_file_state::none?&slots[id.value()-1]:nullptr;
    }
    [[nodiscard]] frontend_file_state effective_state(const frontend_include& item) const noexcept {
        if(item.state!=frontend_file_state::ready) return item.state;
        const auto* f=find(item.target);return f?f->state:frontend_file_state::invalid;
    }
    [[nodiscard]] const frontend_physical_metrics& metrics() const noexcept { return profile; }
private:
    std::deque<frontend_file> slots;
    frontend_physical_metrics profile;
    friend class frontend_builder;
};
// Physical candidates are speculative; absent/invalid/lexically bad included
// files are reported by future active preprocessing, not by physical discovery.
// Root acquisition/lexical errors are emitted immediately, in catalog order.
[[nodiscard]] server_status prepare_frontend_physical(project_configuration&, operation_id, diagnostic_collection&, frontend_physical&, unsigned workers);
}
