#include "project_configuration.hpp"
#include "project_path.hpp"
#include "file/source_snapshot.hpp"
#include "../filesystem_path.hpp"
#include "../diagnostics/diagnostic_builder.hpp"
#include <algorithm>
#include <unordered_map>
#include <utility>

namespace cw::server {
namespace {
server_status fail(diagnostic_collection& diagnostics, operation_id op,
    const diagnostic_descriptor& descriptor, const std::filesystem::path& path,
    std::string_view detail, server_status status = server_status::project_configuration_invalid) {
    diagnostics.emit(diagnostic(descriptor, op).file(path).detail(detail).build());
    return status;
}
server_status acquisition_failure(diagnostic_collection& diagnostics, operation_id op,
    const std::filesystem::path& path, snapshot_result result) {
    return fail(diagnostics, op, diagnostics::project_configuration_read_failed, path,
        result == snapshot_result::missing ? "Project configuration file does not exist" :
        result == snapshot_result::changed_during_read ? "Project configuration changed during stable acquisition" :
        result == snapshot_result::allocation_failed ? "Cannot allocate Project configuration snapshot" :
        "Cannot acquire Project configuration snapshot",
        result == snapshot_result::allocation_failed ? server_status::io_error : server_status::project_configuration_invalid);
}
}

class project_composer final {
    struct flags { bool declared = false, active = false, visited = false; };
    struct pending_child { file_id id; std::uint32_t parent = no_project_node; };
public:
    project_composer(operation_id op, diagnostic_collection& diagnostics) : op(op), diagnostics(diagnostics) {}
    server_status run(const std::filesystem::path& input, project_configuration& output) {
        std::filesystem::path root;
        if (resolve_project_path(input, root) != project_path_result::success)
            return fail(diagnostics, op, diagnostics::project_configuration_read_failed, input,
                "Cannot resolve root Project configuration path", server_status::io_error);
        file_id id;
        auto status = register_file(root, file_kind::project, false, id);
        if (!succeeded(status)) return status;
        status = acquire(id);
        if (!succeeded(status)) return status;
        status = visit(id, no_project_node, 1);
        if (!succeeded(status)) return status;
        // Roots are first registration order, not traversal order of project nodes.
        for (std::size_t i = 0; i < candidate.catalog.size(); ++i) {
            const file_id f{static_cast<std::uint32_t>(i+1)};
            switch (candidate.catalog[i].kind) {
                case file_kind::header: candidate.header_roots.push_back(f); break;
                case file_kind::source: candidate.source_roots.push_back(f); break;
                case file_kind::assign: candidate.assign_roots.push_back(f); break;
                case file_kind::project: break;
            }
        }
        output = std::move(candidate);
        return server_status::success;
    }
private:
    server_status register_file(const std::filesystem::path& path, file_kind kind, bool declared, file_id& id) {
        filesystem_path_key key;
        if (make_filesystem_path_key(path,key) != filesystem_path_result::success) return server_status::io_error;
        const auto existing = candidate.lookup.find(key);
        if (existing != candidate.lookup.end()) {
            id = existing->second;
            const auto i = id.value()-1;
            if (candidate.catalog[i].kind != kind)
                return fail(diagnostics,op,diagnostics::project_duplicate_construction_input,path,
                    "Physical Project input is used with conflicting file kinds");
            if (declared && kind != file_kind::header && states[i].declared)
                return fail(diagnostics,op,diagnostics::project_duplicate_construction_input,path,
                    kind == file_kind::source ? "Source file is declared more than once" :
                    kind == file_kind::assign ? "Assign file is declared more than once" :
                    "Project configuration is referenced more than once");
            states[i].declared |= declared;
            return server_status::success;
        }
        if (candidate.catalog.size() >= no_project_node-1) return server_status::io_error;
        id = file_id{static_cast<std::uint32_t>(candidate.catalog.size()+1)};
        candidate.catalog.push_back({path,kind,no_project_node});
        states.push_back({declared,false,false});
        candidate.lookup.emplace(std::move(key),id);
        return server_status::success;
    }
    server_status acquire(file_id id) {
        auto& f = candidate.catalog[id.value()-1];
        if (f.snapshot_slot != no_project_node) return server_status::success;
        std::string bytes;
        const auto result = read_source_snapshot(f.path,bytes);
        if (result != snapshot_result::acquired) return acquisition_failure(diagnostics,op,f.path,result);
        if (candidate.snapshots.size() >= no_project_node) return server_status::io_error;
        f.snapshot_slot = static_cast<std::uint32_t>(candidate.snapshots.size());
        candidate.snapshots.emplace_back();
        pending_project_snapshots.push_back(std::make_unique<std::string>(std::move(bytes)));
        return server_status::success;
    }
    server_status visit(file_id id, std::uint32_t parent, std::size_t depth) {
        // Copy path across vector growth, not the bytes. Source storage and
        // physical identity survive every declaration without rereading.
        const auto path = candidate.catalog[id.value()-1].path;
        if (depth > 256) return fail(diagnostics,op,diagnostics::project_configuration_depth_exceeded,path,
            "Project configuration nesting exceeds 256 levels");
        const auto index = id.value()-1;
        if (states[index].active) return fail(diagnostics,op,diagnostics::project_configuration_cycle,path,
            "Recursive Project configuration reference forms a cycle");
        if (states[index].visited) return fail(diagnostics,op,diagnostics::project_duplicate_construction_input,path,
            "Project configuration is referenced more than once");
        states[index].active = true;
        std::vector<project_configuration_dependency> dependencies;
        project_configuration_document document;
        const bool root = parent == no_project_node;
        const auto snapshot_slot = candidate.catalog[index].snapshot_slot;
        auto status = read_project_configuration(*pending_project_snapshots[snapshot_slot],path,op,diagnostics,
            dependencies, root ? project_configuration_scope::root : project_configuration_scope::nested,
            root ? &candidate.pp : nullptr, root ? &candidate.runtime : nullptr, &document);
        if (!succeeded(status)) return status;
        // Freeze the exact allocation before publishing/visiting children.
        candidate.snapshots[snapshot_slot] = std::move(pending_project_snapshots[snapshot_slot]);
        states[index].visited = true;
        std::vector<file_id> resolved; resolved.reserve(dependencies.size());
        // Register every immediate declaration before visiting any nested Project.
        for (const auto& dep : dependencies) {
            auto input = dep.path_type == project_configuration_path_type::absolute ? dep.path : path.parent_path()/dep.path;
            std::filesystem::path child;
            if (resolve_project_path(input,child) != project_path_result::success)
                return fail(diagnostics,op,diagnostics::project_configuration_read_failed,input,
                    "Cannot resolve referenced Project construction input",server_status::io_error);
            file_id child_id;
            status = register_file(child,dep.kind,true,child_id);
            if (!succeeded(status)) return status;
            resolved.push_back(child_id);
            candidate.relations.push_back({id,child_id});
        }
        // One logical edge per (document,file); multiple display occurrences
        // remain in the declaration tree. Keep first-occurrence order.
        const auto first = candidate.relations.size()-resolved.size();
        // Deduplicate with indexed marks, without per-edge hashing or sorting.
        edge_marks.resize(candidate.catalog.size(),file_id{});
        auto write = first;
        for (auto i=first;i<candidate.relations.size();++i) {
            const auto edge=candidate.relations[i];
            if (edge_marks[edge.to.value()-1] == id) continue;
            edge_marks[edge.to.value()-1]=id;
            candidate.relations[write++]=edge;
        }
        candidate.relations.resize(write);
        if (document.nodes.empty() || document.nodes.size() >= no_project_node-candidate.nodes.size()) return server_status::io_error;
        const auto base = static_cast<std::uint32_t>(candidate.nodes.size());
        std::vector<pending_child> children;
        for (std::size_t i=0;i<document.nodes.size();++i) {
            auto& n=document.nodes[i];
            if ((i==0 && n.parent!=no_project_node) || (i!=0 && n.parent>=i)) return server_status::project_configuration_invalid;
            project_tree_node out;
            out.parent = i==0 ? parent : base+n.parent;
            out.document=id;
            out.name=std::move(n.name);
            if (i==0) out.file=id;
            else if (n.dependency!=no_project_node) {
                if (n.dependency>=resolved.size()) return server_status::project_configuration_invalid;
                out.file=resolved[n.dependency];
                out.path_type=dependencies[n.dependency].path_type;
                if (dependencies[n.dependency].kind==file_kind::project)
                    children.push_back({out.file,base+static_cast<std::uint32_t>(i)});
            }
            candidate.nodes.push_back(std::move(out));
        }
        // Match V4 sibling acquisition precedence. A missing later sibling is
        // diagnosed before a malformed earlier sibling is parsed.
        for (const auto& child : children) {
            status=acquire(child.id);
            if (!succeeded(status)) return status;
        }
        for (const auto& child : children) {
            status=visit(child.id,child.parent,depth+1);
            if (!succeeded(status)) return status;
        }
        states[index].active=false;
        return server_status::success;
    }
    operation_id op;
    diagnostic_collection& diagnostics;
    project_configuration candidate;
    // Mutable construction-only staging, indexed by the existing snapshot slot.
    std::vector<std::unique_ptr<std::string>> pending_project_snapshots;
    std::vector<flags> states;
    std::vector<file_id> edge_marks;
};

server_status compose_project_configuration(const std::filesystem::path& path,operation_id op,
    diagnostic_collection& diagnostics,project_configuration& output) {
    try { return project_composer(op,diagnostics).run(path,output); }
    catch (...) { return server_status::io_error; }
}

std::string_view project_configuration::snapshot(file_id id) const noexcept {
    const auto* file=find(id);
    return file && file->snapshot_slot < snapshots.size() ? std::string_view{*snapshots[file->snapshot_slot]} : std::string_view{};
}
namespace {
std::string_view slice(std::string_view bytes,std::uint32_t offset,std::uint32_t length) noexcept {
    if (offset > bytes.size() || length > bytes.size()-offset) return {};
    return bytes.substr(offset,length);
}
std::string_view trim(std::string_view s) noexcept {
    while (!s.empty() && (s.front()==' ' || s.front()=='\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back()==' ' || s.back()=='\t')) s.remove_suffix(1);
    return s;
}
struct assign_failure { std::uint32_t offset=0,length=0; std::string_view detail; };
server_status parse_assign(file_id file,std::string_view bytes,std::vector<project_assign_record>& records,assign_failure& failure) {
    for (std::size_t begin=0;begin<=bytes.size();) {
        const auto newline=bytes.find('\n',begin);
        auto end=newline==std::string_view::npos ? bytes.size() : newline;
        if(end>begin && bytes[end-1]=='\r') --end;
        const auto line=trim(bytes.substr(begin,end-begin));
        if(!line.empty()) {
            const auto equal=line.find('='),tab=line.find('\t');
            const auto invalid=[&](std::string_view detail){failure={static_cast<std::uint32_t>(begin),static_cast<std::uint32_t>(end-begin),detail};return server_status::project_configuration_invalid;};
            std::string_view source,target;
            if(equal!=std::string_view::npos) {
                if(tab!=std::string_view::npos || line.find('=',equal+1)!=std::string_view::npos) return invalid("Assign line must contain exactly one '=' or one tab separator");
                target=trim(line.substr(0,equal));source=trim(line.substr(equal+1));
            } else {
                if(tab==std::string_view::npos || line.find('\t',tab+1)!=std::string_view::npos) return invalid("Assign line must contain exactly one '=' or one tab separator");
                source=trim(line.substr(0,tab));target=trim(line.substr(tab+1));
            }
            if(source.empty()||target.empty()) return invalid("Assign source and target must both be non-empty");
            records.push_back({file,static_cast<std::uint32_t>(source.data()-bytes.data()),static_cast<std::uint32_t>(source.size()),
                static_cast<std::uint32_t>(target.data()-bytes.data()),static_cast<std::uint32_t>(target.size())});
        }
        if(newline==std::string_view::npos) break;
        begin=newline+1;
    }
    return server_status::success;
}
}
std::string_view project_configuration::assign_source(const project_assign_record& r) const noexcept {return slice(snapshot(r.file),r.source_offset,r.source_length);}
std::string_view project_configuration::assign_target(const project_assign_record& r) const noexcept {return slice(snapshot(r.file),r.target_offset,r.target_length);}
server_status prepare_project_assigns(project_configuration& cfg,operation_id op,diagnostic_collection& diagnostics) {
    if (cfg.prepared) return server_status::success;
    try {
        std::vector<std::string> bytes(cfg.assign_roots.size());
        std::vector<project_assign_record> records;
        // Acquire all files before parsing any, as in V4 PUBLISH.
        for (std::size_t i=0;i<bytes.size();++i) {
            const auto& path=cfg.find(cfg.assign_roots[i])->path;
            const auto result=read_source_snapshot(path,bytes[i]);
            if(result!=snapshot_result::acquired) return result==snapshot_result::missing ? server_status::project_configuration_invalid : server_status::io_error;
        }
        for (std::size_t i=0;i<bytes.size();++i) {
            assign_failure failure;
            const auto id=cfg.assign_roots[i];
            const auto status=parse_assign(id,bytes[i],records,failure);
            if(!succeeded(status)) {
                const auto source=diagnostics.add_source(cfg.find(id)->path,std::move(bytes[i]));
                diagnostics.emit(diagnostic(diagnostics::project_assign_invalid,op).location(diagnostics.locate(source,failure.offset,failure.length)).detail(failure.detail).build());
                return status;
            }
        }
        if(bytes.size()>no_project_node-cfg.snapshots.size()) return server_status::io_error;
        std::vector<std::unique_ptr<const std::string>> owned;
        owned.reserve(bytes.size());
        for (auto& body:bytes) owned.push_back(std::make_unique<const std::string>(std::move(body)));
        cfg.snapshots.reserve(cfg.snapshots.size()+owned.size());
        for (std::size_t i=0;i<owned.size();++i) {
            cfg.catalog[cfg.assign_roots[i].value()-1].snapshot_slot=static_cast<std::uint32_t>(cfg.snapshots.size());
            cfg.snapshots.push_back(std::move(owned[i]));
        }
        cfg.records=std::move(records);
        cfg.prepared=true;
        return server_status::success;
    } catch (...) { return server_status::io_error; }
}
}
