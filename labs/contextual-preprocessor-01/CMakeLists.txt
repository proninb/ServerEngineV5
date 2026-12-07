cmake_minimum_required(VERSION 3.20)
project(V5ContextualPreprocessor01 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
find_package(Threads REQUIRED)
add_executable(contextual_pp_bench bench.cpp)
add_executable(contextual_pp_tests tests/pp_tests.cpp)
foreach(t contextual_pp_bench contextual_pp_tests)
  target_include_directories(${t} PRIVATE ../../compiler/source)
  target_link_libraries(${t} PRIVATE Threads::Threads)
  if(MSVC)
    target_compile_options(${t} PRIVATE /W4 /permissive- /EHsc /utf-8)
  else()
    target_compile_options(${t} PRIVATE -Wall -Wextra -Wpedantic)
  endif()
endforeach()
enable_testing()
add_test(NAME contextual_pp_contract COMMAND contextual_pp_tests)
set_tests_properties(contextual_pp_contract PROPERTIES TIMEOUT 90)
add_test(NAME contextual_pp_native_oracle COMMAND "${CMAKE_COMMAND}"
  "-DCOMPILER=${CMAKE_CXX_COMPILER}" "-DMSVC_MODE=${MSVC}"
  "-DBENCH=$<TARGET_FILE:contextual_pp_bench>"
  "-DORACLE=${CMAKE_CURRENT_SOURCE_DIR}/oracle"
  "-DSCRATCH=${CMAKE_CURRENT_BINARY_DIR}/oracle-output"
  -P "${CMAKE_CURRENT_SOURCE_DIR}/oracle/compare.cmake")
set_tests_properties(contextual_pp_native_oracle PROPERTIES TIMEOUT 90)
