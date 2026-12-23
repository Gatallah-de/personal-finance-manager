cmake_minimum_required(VERSION 3.25)

project(finance
    VERSION 0.1.0
    DESCRIPTION "Personal finance manager: bank CSV import, rules, budgets, reports"
    HOMEPAGE_URL "https://github.com/Gatallah-de/personal-finance-manager"
    LANGUAGES C CXX)

if(PROJECT_SOURCE_DIR STREQUAL PROJECT_BINARY_DIR)
    message(FATAL_ERROR "In-source builds are not supported. Use a preset: cmake --preset debug")
endif()

option(FINANCE_BUILD_TESTS "Build the test suite" ${PROJECT_IS_TOP_LEVEL})
option(FINANCE_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Put all executables in one place so `bin/finance` and the test runner are easy to find.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/bin)

list(APPEND CMAKE_MODULE_PATH ${PROJECT_SOURCE_DIR}/cmake)
include(CompilerWarnings)
include(Dependencies)

add_subdirectory(src)

if(FINANCE_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
