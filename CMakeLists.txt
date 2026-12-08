cmake_minimum_required(VERSION 3.25)
project(ServerEngineV5 VERSION 5.0.0 LANGUAGES CXX)

# One root build for production components. Labs remain separate experiments.
option(BUILD_TESTING "Build ServerEngineV5 regression executables" ON)
include(cmake/ServerEngineSources.cmake)

# No production server target yet: the Server lifecycle/entrypoint is not
# implemented. Do not manufacture a stub ServerEngineV5.exe or link V4.
# When the real server target is introduced, attach the same internal sources
# with v5_add_project_configuration(ServerEngineV5).

if(BUILD_TESTING)
    enable_testing()
    add_executable(v5_diagnostic_contract
        tests/diagnostics/diagnostic_contract.cpp)
    v5_add_diagnostics(v5_diagnostic_contract)
    v5_configure_executable(v5_diagnostic_contract)
    add_test(NAME v5_diagnostic_contract COMMAND v5_diagnostic_contract)

    add_executable(v5_core_contract tests/core/core_contract.cpp)
    v5_add_core_foundation(v5_core_contract)
    v5_configure_executable(v5_core_contract)
    add_test(NAME v5_core_contract COMMAND v5_core_contract)

    # Exact V4 regression source, now compiled only against V5 source files.
    add_executable(v5_server_configuration tests/server_configuration_tests.cpp)
    v5_add_core_foundation(v5_server_configuration)
    v5_configure_executable(v5_server_configuration)
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/tests/server-configuration")
    add_test(NAME v5_server_configuration COMMAND v5_server_configuration)
    set_tests_properties(v5_server_configuration PROPERTIES
        WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/tests/server-configuration")
    # Project configuration and original runtime/Task schema regressions.
    add_executable(v5_project_contract tests/project/project_contract.cpp)
    add_executable(v5_project_runtime_configuration tests/project_runtime_configuration_tests.cpp)
    add_executable(v5_task_configuration tests/task_configuration_tests.cpp)
    add_executable(v5_task_configuration_negative tests/task_config_02_negative_tests.cpp)
    foreach(target IN ITEMS v5_project_contract v5_project_runtime_configuration v5_task_configuration v5_task_configuration_negative)
        v5_add_project_configuration(${target})
        v5_configure_executable(${target})
        file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/tests/${target}")
        add_test(NAME ${target} COMMAND ${target})
        set_tests_properties(${target} PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/tests/${target}")
    endforeach()

    # Physical frontend and a separate lexical differential driver. No V4 source
    # or separate production library is linked into either target.
    find_package(Threads REQUIRED)
    add_executable(v5_frontend_physical_contract tests/frontend/frontend_physical_contract.cpp)
    v5_add_frontend_physical(v5_frontend_physical_contract)
    v5_configure_executable(v5_frontend_physical_contract)
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/tests/v5_frontend_physical_contract")
    add_test(NAME v5_frontend_physical_contract COMMAND v5_frontend_physical_contract)
    set_tests_properties(v5_frontend_physical_contract PROPERTIES
        WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/tests/v5_frontend_physical_contract")
    add_executable(v5_lexer_oracle tests/frontend/lexer_oracle.cpp)
    v5_add_frontend_physical(v5_lexer_oracle)
    v5_configure_executable(v5_lexer_oracle)

    add_executable(v5_frontend_contextual_contract tests/frontend/frontend_contextual_contract.cpp)
    v5_add_frontend_contextual(v5_frontend_contextual_contract)
    v5_configure_executable(v5_frontend_contextual_contract)
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/tests/v5_frontend_contextual_contract")
    add_test(NAME v5_frontend_contextual_contract COMMAND v5_frontend_contextual_contract)
    set_tests_properties(v5_frontend_contextual_contract PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/tests/v5_frontend_contextual_contract")
    add_executable(v5_contextual_oracle tests/frontend/contextual_oracle.cpp)
    v5_add_frontend_contextual(v5_contextual_oracle)
    v5_configure_executable(v5_contextual_oracle)

    add_executable(v5_semantic_identity_contract tests/semantic/identity_contract.cpp)
    v5_add_semantic_identity(v5_semantic_identity_contract)
    v5_configure_executable(v5_semantic_identity_contract)
    add_test(NAME v5_semantic_identity_contract COMMAND v5_semantic_identity_contract)
    add_executable(v5_semantic_frontend_contract tests/semantic/semantic_frontend_contract.cpp)
    v5_add_frontend_contextual(v5_semantic_frontend_contract)
    v5_add_semantic_identity(v5_semantic_frontend_contract)
    v5_configure_executable(v5_semantic_frontend_contract)
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/tests/v5_semantic_frontend_contract")
    add_test(NAME v5_semantic_frontend_contract COMMAND v5_semantic_frontend_contract)
    set_tests_properties(v5_semantic_frontend_contract PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/tests/v5_semantic_frontend_contract")

    add_executable(v5_header_source_slice_contract tests/semantic/header_source_slice_contract.cpp)
    v5_add_header_source_slice(v5_header_source_slice_contract)
    v5_configure_executable(v5_header_source_slice_contract)
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/tests/v5_header_source_slice_contract")
    add_test(NAME v5_header_source_slice_contract COMMAND v5_header_source_slice_contract)
    set_tests_properties(v5_header_source_slice_contract PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/tests/v5_header_source_slice_contract")

    add_executable(v5_prepared_types_contract tests/semantic/prepared_types_contract.cpp)
    v5_add_prepared_types(v5_prepared_types_contract)
    v5_configure_executable(v5_prepared_types_contract)
    add_test(NAME v5_prepared_types_contract COMMAND v5_prepared_types_contract)

    add_executable(v5_semantic_objects_contract tests/semantic/semantic_objects_contract.cpp)
    v5_add_semantic_objects(v5_semantic_objects_contract)
    v5_configure_executable(v5_semantic_objects_contract)
    add_test(NAME v5_semantic_objects_contract COMMAND v5_semantic_objects_contract)

    add_executable(v5_header_compiler_contract tests/semantic/header_compiler_contract.cpp)
    v5_add_header_compiler(v5_header_compiler_contract)
    v5_configure_executable(v5_header_compiler_contract)
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/tests/v5_header_compiler_contract")
    add_test(NAME v5_header_compiler_contract COMMAND v5_header_compiler_contract)
    set_tests_properties(v5_header_compiler_contract PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/tests/v5_header_compiler_contract")
endif()
