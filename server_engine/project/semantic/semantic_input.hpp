/* Lazy canonical-name boundary. The parser owns declaration/WHO decisions. */
#pragma once
#include "identity.hpp"
#include "../frontend/frontend_contextual.hpp"
namespace cw::server {
struct canonical_token final {
    frontend_semantic_token source;
    string_id identifier; // effective spelling; raw spelling and range retained
};
class semantic_token_input final {
public:
    semantic_token_input(const project_configuration& cfg,const frontend_physical& physical,
        const frontend_contextual& contextual,const frontend_root& root,string_table& strings) noexcept
        : cursor(cfg,physical,contextual,root),strings(strings){}
    // EOF: success with invalid kind. Failure is sticky. No speculative WHO.
    [[nodiscard]] server_status next(canonical_token& out) noexcept {
        out={};
        if(!succeeded(status))return status;
        if(!cursor.next(out.source)) {
            out={};if(!cursor.valid())status=server_status::project_artifact_invalid;
            return status;
        }
        if(out.source.physical.kind==token_kind::identifier) {
            status=strings.intern(out.source.identifier,out.identifier);
            if(!succeeded(status))out={};
        }
        return status;
    }
private:
    frontend_token_cursor cursor;
    string_table& strings;
    server_status status=server_status::success;
};
}
