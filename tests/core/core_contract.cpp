/* Independent foundation regression checks; original V4 configuration test remains separate. */
#include "server_status.hpp"
#include "server_state.hpp"
#include "server_mode.hpp"
#include "operation.hpp"
#include "configuration/server_configuration_loader.hpp"
#include "diagnostics/diagnostic_builder.hpp"
#include "diagnostics/diagnostic_formatter.hpp"
#include "filesystem_path.hpp"
#include "shared_memory_name.hpp"
#include "json/json.hpp"
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace cw::server;
unsigned checks = 0;
void require(bool good, std::string_view what) {
    if (!good) throw std::runtime_error(std::string(what));
    ++checks;
}

void status_contract() {
    constexpr std::array statuses{
        server_status::success, server_status::invalid_configuration,
        server_status::project_configuration_invalid, server_status::io_error,
        server_status::unsupported, server_status::license_read_failed,
        server_status::license_invalid, server_status::license_expired,
        server_status::server_lease_read_failed, server_status::server_lease_invalid,
        server_status::server_lease_not_active, server_status::server_lease_expired,
        server_status::server_identity_start_failed, server_status::authentication_start_failed,
        server_status::access_denied, server_status::project_already_loaded,
        server_status::project_not_loaded, server_status::project_load_failed,
        server_status::project_artifact_invalid, server_status::project_runtime_failed,
        server_status::runtime_query_invalid, server_status::runtime_query_not_found,
        server_status::runtime_ic_invalid, server_status::runtime_ic_not_found,
        server_status::runtime_ic_type_mismatch, server_status::runtime_ic_failed,
        server_status::runtime_state_invalid, server_status::communication_invalid_request,
        server_status::communication_start_failed
    };
    for (std::size_t i = 0; i < statuses.size(); ++i) {
        require(static_cast<std::size_t>(statuses[i]) == i, "server_status ordinal");
        require(succeeded(statuses[i]) == (i == 0), "success predicate");
    }
    constexpr std::array states{project_state::unloaded, project_state::loaded,
        project_state::run, project_state::freeze, project_state::resetting_ic,
        project_state::snapping_ic, project_state::stopped};
    for (std::size_t i = 0; i < states.size(); ++i) {
        auto s = states[i];
        bool idle = i == 1 || i == 3 || i == 6;
        require(static_cast<unsigned>(s) == i, "project_state ordinal");
        require(project_state_can_run(s) == idle, "run predicate");
        require(project_state_can_freeze(s) == (i == 2), "freeze predicate");
        require(project_state_can_unload(s) == idle, "unload predicate");
        require(project_state_can_ic(s) == idle, "IC predicate");
    }
    require(server_state_snapshot{}.project == project_state::unloaded, "initial state");
    require(static_cast<unsigned>(server_mode::full) == 0 && static_cast<unsigned>(server_mode::demo) == 1, "mode ordinals");
    require(!operation_id{} && operation_id{42}.value() == 42 && operation_id{42} != operation_id{43}, "operation identity");
}

struct events final : json_event_handler {
    std::string sequence;
    std::vector<std::string> strings;
    std::size_t last_offset = 0, last_length = 0;
    bool offset_valid = true;
    std::size_t source_size = 0;
    bool overflow_rejected = false;
    bool integer_seen = false;
    bool number_seen = false;
    bool boolean_seen = false;
    bool null_seen = false;
    void location(std::size_t offset, std::size_t length) override {
        last_offset = offset; last_length = length;
        if (offset > source_size || length > source_size - offset) offset_valid = false;
    }
    void object_begin() override { sequence += '{'; }
    void object_end() override { sequence += '}'; }
    void array_begin() override { sequence += '['; }
    void array_end() override { sequence += ']'; }
    void key(std::string_view k) override { sequence += 'k'; strings.emplace_back(k); }
    void value(json_value_view v) override {
        sequence += 'v';
        switch (v.kind()) {
        case json_value_kind::string: { std::string s; if (!v.get(s)) throw std::runtime_error("string extraction"); strings.push_back(s); break; }
        case json_value_kind::integer: {
            std::uint64_t n = 0; std::uint8_t small = 19;
            integer_seen = v.get(n) && n == 256;
            overflow_rejected = !v.get(small) && small == 19;
            break;
        }
        case json_value_kind::number: { double d = 0; int i = 42; number_seen = v.get(d) && d == 1.5 && !v.get(i) && i == 42; break; }
        case json_value_kind::boolean: { bool b = false; boolean_seen = v.get(b) && b; break; }
        case json_value_kind::null_value: null_seen = v.is_null(); break;
        }
    }
};

void json_contract() {
    const std::string text = "/* lead */{\"\\u006b\":[256,1.5,true,null,\"\\uD83D\\uDE00\"]}// tail\n";
    events e; e.source_size = text.size();
    require(parse_json(text, e).ok(), "JSON comments and escaped strings");
    require(e.sequence == "{k[vvvvv]}", "JSON event order");
    require(e.strings == std::vector<std::string>{"k", "\xF0\x9F\x98\x80"}, "decoded Unicode");
    require(e.offset_valid, "source event range");
    require(e.integer_seen && e.overflow_rejected, "range checked integral get");
    require(e.number_seen, "typed numeric get");
    require(e.boolean_seen && e.null_seen, "boolean/null get");
    const std::array<std::string,7> bad{
        "{", "[1,]", "\"\\q\"", "\"\\uD800\"", "01", "/* unclosed", "\"\xC0\xAF\""
    };
    for (const auto& b : bad) {
        events invalid; invalid.source_size = b.size();
        auto r = parse_json(b, invalid);
        require(!r.ok() && r.offset <= b.size(), "reject malformed JSON with offset");
    }
    json_writer writer;
    require(writer.begin_object() && writer.key("key") && writer.begin_array() && writer.number(256)
        && writer.number(1.5) && writer.boolean(true) && writer.null() && writer.string("\"\n\\")
        && writer.end_array() && writer.end_object() && writer.complete(), "writer state and escaping");
    events back; back.source_size = writer.view().size();
    require(parse_json(writer.view(), back).ok(), "writer roundtrip");
    require(back.sequence == "{k[vvvvv]}" && back.strings == std::vector<std::string>{"key", "\"\n\\"}, "writer decoded equivalence");
    writer.clear();
    require(writer.begin_object() && !writer.number(1) && !writer.valid() && !writer.complete(), "invalid writer ordering");
    writer.clear();
    require(!writer.number(std::numeric_limits<double>::infinity()) && !writer.complete(), "nonfinite writer rejection");
}

void path_contract() {
    std::filesystem::path p;
    const std::string name = "UnitPro-\xD0\xA2\xD0\xB5\xD1\x81\xD1\x82.h";
    require(filesystem_path_from_utf8(name, p) == filesystem_path_result::success, "UTF-8 path decode");
    std::string result;
    require(filesystem_path_to_utf8(p, result) == filesystem_path_result::success && result == name, "UTF-8 path roundtrip");
    require(filesystem_path_from_utf8("\xC0\xAF", p) == filesystem_path_result::invalid_utf8, "invalid UTF-8 path rejection");
    require(valid_shared_memory_name("CW.ServerEngineV5_1-test"), "valid SHM name");
    require(!valid_shared_memory_name("") && !valid_shared_memory_name("bad/name") && !valid_shared_memory_name("bad\\name"), "invalid SHM names");
    require(valid_shared_memory_name(std::string(128,'x')) && !valid_shared_memory_name(std::string(129,'x')), "SHM name length");
}

struct cleanup_file { std::filesystem::path path; ~cleanup_file() { std::error_code ec; std::filesystem::remove(path, ec); } };
void configuration_failure_contract() {
    const auto path = std::filesystem::current_path() / "v5_core_invalid_configuration.json";
    // CTest runs in a private fresh build directory. Never touch an existing input.
    require(!std::filesystem::exists(path), "configuration fixture path unused");
    cleanup_file cleanup{path};
    server_configuration config; config.version = 77;
    diagnostic_collection diagnostics;
    diagnostics.emit(diagnostic(cw::server::diagnostics::project_duplicate_alias, operation_id{7}).detail("prior record").build());
    require(load_server_configuration(path, operation_id{8}, diagnostics, config) == server_status::io_error, "missing config I/O status");
    require(diagnostics.records().size() == 2 && diagnostics.records()[0].operation.value() == 7 && diagnostics.records()[1].id == cw::server::diagnostics::configuration_read_failed.id && diagnostics.records()[1].operation.value() == 8, "append to caller-owned diagnostics");
    require(config.version == 77, "missing config does not overwrite candidate");
    const std::string malformed = "{\n  \"version\": @\n}";
    { std::ofstream f(path, std::ios::binary); f << malformed; require(static_cast<bool>(f), "write isolated malformed fixture"); }
    events e; e.source_size = malformed.size(); auto parsed = parse_json(malformed, e);
    require(!parsed.ok(), "malformed fixture parser error");
    diagnostics.clear();
    require(load_server_configuration(path, operation_id{9}, diagnostics, config) == server_status::invalid_configuration, "syntax failure status");
    auto records = diagnostics.records();
    require(records.size() == 1 && records[0].id == cw::server::diagnostics::configuration_invalid_json.id && records[0].operation.value() == 9, "syntax diagnostic identity");
    require(records[0].location.offset == parsed.offset && records[0].location.length == parsed.length && records[0].location.line == 2 && records[0].location.has_position(), "exact JSON failure range");
    require(records[0].detail == json_error_message(parsed.code) && config.version == 77, "failure detail and transactional config");
    std::ostringstream formatted; format_diagnostics(formatted, diagnostics);
    require(formatted.str().find("error:") != std::string::npos && formatted.str().find("detail:") != std::string::npos, "configuration diagnostic rendering");
}
}
int main() {
    try {
        status_contract(); json_contract(); path_contract(); configuration_failure_contract();
        std::cout << "CORE_FOUNDATION_CONTRACT_PASS " << checks << " checks\n";
        return 0;
    } catch (const std::exception& e) { std::cerr << "CORE_FOUNDATION_CONTRACT_FAIL " << e.what() << '\n'; return 1; }
}
