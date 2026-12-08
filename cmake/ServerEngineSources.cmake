# Internal component source lists, not independent binary libraries.
include_guard(GLOBAL)

function(v5_add_diagnostics target)
    get_target_property(kind "${target}" TYPE)
    if(NOT kind STREQUAL "EXECUTABLE")
        message(FATAL_ERROR "Diagnostics must be attached to a V5 executable")
    endif()
    get_target_property(attached "${target}" V5_DIAGNOSTICS_ATTACHED)
    if(attached)
        message(FATAL_ERROR "Diagnostics already attached to ${target}")
    endif()
    set_property(TARGET "${target}" PROPERTY V5_DIAGNOSTICS_ATTACHED TRUE)
    set(root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/..")
    target_sources("${target}" PRIVATE
        "${root}/server_engine/diagnostics/diagnostic_collection.cpp"
        "${root}/server_engine/diagnostics/diagnostic_formatter.cpp"
        "${root}/server_engine/diagnostics/diagnostic_source_cache.cpp")
    target_include_directories("${target}" PRIVATE "${root}/server_engine")
endfunction()

function(v5_configure_executable target)
    target_compile_features("${target}" PRIVATE cxx_std_20)
    set_target_properties("${target}" PROPERTIES
        CXX_STANDARD 20 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)
    if(MSVC)
        target_compile_options("${target}" PRIVATE /W4 /permissive-)
    else()
        target_compile_options("${target}" PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endfunction()

# The shared foundation attaches production translation units directly.
function(v5_add_core_foundation target)
    get_target_property(kind "${target}" TYPE)
    if(NOT kind STREQUAL "EXECUTABLE")
        message(FATAL_ERROR "Core foundation must be attached to a V5 executable")
    endif()
    get_target_property(attached "${target}" V5_CORE_FOUNDATION_ATTACHED)
    if(attached)
        message(FATAL_ERROR "Core foundation already attached to ${target}")
    endif()
    set_property(TARGET "${target}" PROPERTY V5_CORE_FOUNDATION_ATTACHED TRUE)
    get_target_property(diagnostics "${target}" V5_DIAGNOSTICS_ATTACHED)
    if(NOT diagnostics)
        v5_add_diagnostics("${target}")
    endif()
    set(root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/..")
    target_sources("${target}" PRIVATE
        "${root}/server_engine/filesystem_path.cpp"
        "${root}/server_engine/json/json_parser.cpp"
        "${root}/server_engine/configuration/server_configuration_loader.cpp")
endfunction()

# Production Project configuration: no Graph, V4 kernel or separate library.
function(v5_add_project_configuration target)
    get_target_property(attached "${target}" V5_PROJECT_CONFIGURATION_ATTACHED)
    if(attached)
        message(FATAL_ERROR "Project configuration already attached to ${target}")
    endif()
    set_property(TARGET "${target}" PROPERTY V5_PROJECT_CONFIGURATION_ATTACHED TRUE)
    get_target_property(core "${target}" V5_CORE_FOUNDATION_ATTACHED)
    if(NOT core)
        v5_add_core_foundation("${target}")
    endif()
    set(root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/..")
    target_sources("${target}" PRIVATE
        "${root}/server_engine/project/project_configuration.cpp"
        "${root}/server_engine/project/project_configuration_loader.cpp"
        "${root}/server_engine/project/project_path.cpp"
        "${root}/server_engine/project/file/source_snapshot.cpp"
        "${root}/server_engine/project/task/task_configuration.cpp")
endfunction()

# Production physical frontend; the same sources are attached directly to tests and the future Server.
function(v5_add_frontend_physical target)
    get_target_property(attached "${target}" V5_FRONTEND_PHYSICAL_ATTACHED)
    if(attached)
        message(FATAL_ERROR "Frontend physical sources already attached to ${target}")
    endif()
    set_property(TARGET "${target}" PROPERTY V5_FRONTEND_PHYSICAL_ATTACHED TRUE)
    get_target_property(configured "${target}" V5_PROJECT_CONFIGURATION_ATTACHED)
    if(NOT configured)
        v5_add_project_configuration("${target}")
    endif()
    set(root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/..")
    target_sources("${target}" PRIVATE
        "${root}/server_engine/project/frontend/lexer.cpp"
        "${root}/server_engine/project/frontend/lexical_stream.cpp"
        "${root}/server_engine/project/frontend/frontend_physical.cpp")
    target_link_libraries("${target}" PRIVATE Threads::Threads)
endfunction()

# Contextual projection attaches the same production physical and semantic frontend.
function(v5_add_frontend_contextual target)
    get_target_property(attached "${target}" V5_FRONTEND_CONTEXTUAL_ATTACHED)
    if(attached)
        message(FATAL_ERROR "Contextual frontend already attached to ${target}")
    endif()
    set_property(TARGET "${target}" PROPERTY V5_FRONTEND_CONTEXTUAL_ATTACHED TRUE)
    get_target_property(physical "${target}" V5_FRONTEND_PHYSICAL_ATTACHED)
    if(NOT physical)
        v5_add_frontend_physical("${target}")
    endif()
    set(root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/..")
    target_sources("${target}" PRIVATE "${root}/server_engine/project/frontend/frontend_contextual.cpp")
endfunction()

# Fresh-PUBLISH semantic name and WHO identity. No Graph or persistence dependency.
function(v5_add_semantic_identity target)
    get_target_property(attached "${target}" V5_SEMANTIC_IDENTITY_ATTACHED)
    if(attached)
        message(FATAL_ERROR "Semantic identity already attached to ${target}")
    endif()
    set_property(TARGET "${target}" PROPERTY V5_SEMANTIC_IDENTITY_ATTACHED TRUE)
    get_target_property(kind "${target}" TYPE)
    if(NOT kind STREQUAL "EXECUTABLE")
        message(FATAL_ERROR "Semantic identity must be attached to a V5 executable")
    endif()
    set(root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/..")
    target_include_directories("${target}" PRIVATE "${root}/server_engine")
    target_sources("${target}" PRIVATE
        "${root}/server_engine/project/string/string_table.cpp"
        "${root}/server_engine/project/semantic/identity.cpp")
endfunction()

# Scoped Header/Source experiment, not a second production parser.
function(v5_add_header_source_slice target)
    v5_add_frontend_contextual("${target}")
    v5_add_semantic_identity("${target}")
    set(root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/..")
    target_sources("${target}" PRIVATE "${root}/server_engine/project/semantic/header_source_slice.cpp")
endfunction()

# Native Header type destination, not an independent library or parser.
function(v5_add_prepared_types target)
    get_target_property(attached "${target}" V5_PREPARED_TYPES_ATTACHED)
    if(attached)
        message(FATAL_ERROR "Prepared types already attached to ${target}")
    endif()
    set_property(TARGET "${target}" PROPERTY V5_PREPARED_TYPES_ATTACHED TRUE)
    get_target_property(identity "${target}" V5_SEMANTIC_IDENTITY_ATTACHED)
    if(NOT identity)
        v5_add_semantic_identity("${target}")
    endif()
    set(root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/..")
    target_sources("${target}" PRIVATE "${root}/server_engine/project/semantic/prepared_types.cpp")
endfunction()

# Shared semantic object destination, using the same native prepared types.
function(v5_add_semantic_objects target)
    get_target_property(attached "${target}" V5_SEMANTIC_OBJECTS_ATTACHED)
    if(attached)
        message(FATAL_ERROR "Semantic objects already attached to ${target}")
    endif()
    set_property(TARGET "${target}" PROPERTY V5_SEMANTIC_OBJECTS_ATTACHED TRUE)
    get_target_property(types "${target}" V5_PREPARED_TYPES_ATTACHED)
    if(NOT types)
        v5_add_prepared_types("${target}")
    endif()
    set(root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/..")
    target_sources("${target}" PRIVATE "${root}/server_engine/project/semantic/semantic_objects.cpp")
endfunction()

# Single native Header compiler, attached directly to an executable.
function(v5_add_header_compiler target)
    get_target_property(attached "${target}" V5_HEADER_COMPILER_ATTACHED)
    if(attached)
        message(FATAL_ERROR "Header compiler already attached to ${target}")
    endif()
    set_property(TARGET "${target}" PROPERTY V5_HEADER_COMPILER_ATTACHED TRUE)
    get_target_property(context "${target}" V5_FRONTEND_CONTEXTUAL_ATTACHED)
    if(NOT context)
        v5_add_frontend_contextual("${target}")
    endif()
    get_target_property(objects "${target}" V5_SEMANTIC_OBJECTS_ATTACHED)
    if(NOT objects)
        v5_add_semantic_objects("${target}")
    endif()
    set(root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/..")
    target_sources("${target}" PRIVATE "${root}/server_engine/project/semantic/header_compiler.cpp")
endfunction()
