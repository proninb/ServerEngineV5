cmake_minimum_required(VERSION 3.25)
project(V5DiagnosticsLegacyEntry LANGUAGES CXX)

# Legacy configure entrypoint only. The root owns all targets and tests.
option(BUILD_TESTING "Build ServerEngineV5 regression executables" ON)
if(BUILD_TESTING)
    enable_testing()
endif()
get_filename_component(ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
add_subdirectory("${ROOT}" "${CMAKE_CURRENT_BINARY_DIR}/v5-root")
