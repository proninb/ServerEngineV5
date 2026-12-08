#include "diagnostics/compiler_diagnostics.hpp"
#include "diagnostics/diagnostic_formatter.hpp"
#include "diagnostics/diagnostic_registry.hpp"
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
using namespace cw::server;
unsigned checks=0;
void check(bool value, const char* label) {
    if (!value) throw std::runtime_error(label);
    ++checks;
}
int main() try {
    check(diagnostic_descriptors.size()==63, "all descriptors registered");
#define V5_DIAGNOSTIC(symbol, number) \
    check(diagnostics::symbol.id.value()==number && diagnostic_registry.find(diagnostic_id{number}) && \
        diagnostic_registry.find(diagnostic_id{number})->name==diagnostics::symbol.name, #symbol);
#include "diagnostic_catalog.inc"
#undef V5_DIAGNOSTIC
    check(!diagnostic_registry.find(diagnostic_id{0}), "invalid id");
    diagnostic_collection d;
    const auto file=d.add_source("fixture.hpp", "one\n\tbad;\n");
    auto loc=d.locate(file,5,3);
    check(loc.offset==5 && loc.length==3 && loc.line==2 && loc.column==2, "byte coordinates");
    check(loc.file_id==file && loc.has_range(), "source identity");
    d.emit(diagnostic(diagnostics::project_duplicate_initialization,operation_id{9}).location(loc).detail("first warning").build());
    check(!d.has_errors() && d.records().size()==1, "warning not failure");
    emit_compiler_failure(d,operation_id{9},compiler_failure_kind::semantic,loc,"unknown member");
    check(d.has_errors() && d.records().size()==2,"error state");
    check(d.records()[1].operation.value()==9 && d.records()[1].id.value()==2025,"operation correlation");
    check(compiler_descriptor(compiler_failure_kind::lexical).id.value()==2017,"lexical id");
    check(compiler_descriptor(compiler_failure_kind::preprocessing).id.value()==2019,"preprocessing id");
    check(compiler_descriptor(compiler_failure_kind::syntax).id.value()==2025,"syntax id");
    check(compiler_descriptor(compiler_failure_kind::unsupported).id.value()==2025,"unsupported id");
    std::ostringstream rendered; format_diagnostics(rendered,d);
    auto text=rendered.str();
    check(text.find("Unknown diagnostic")==std::string::npos,"2034 registered");
    check(text.find("fixture.hpp:2:2:")!=std::string::npos,"formatter coordinates");
    check(text.find("detail: unknown member")!=std::string::npos && text.find('^')!=std::string::npos,"source range and detail");
    d.sort_deterministic();
    check(d.records()[0].id.value()==2025 && d.records()[1].id.value()==2034,"deterministic ordering");
    d.clear(); check(d.empty()&&!d.has_errors(),"clear operation");
    bool invalid=false; try{(void)compiler_descriptor(compiler_failure_kind::none);}catch(const std::invalid_argument&){invalid=true;}
    check(invalid,"reject none failure");
    std::cout<<"DIAGNOSTICS_CORE_PASS "<<checks<<" checks\n";
    return 0;
} catch(const std::exception& e){std::cerr<<"DIAGNOSTICS_CORE_FAIL "<<e.what()<<'\n';return 1;}
