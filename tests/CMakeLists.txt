include(Catch)

add_executable(finance_tests
    unit/test_core_misc.cpp
    unit/test_import_core.cpp
    unit/test_money.cpp
    unit/test_paths.cpp
    unit/test_payee.cpp
    unit/test_recurring.cpp
    unit/test_rules.cpp
    unit/test_sqlite.cpp
    unit/test_tui.cpp
    unit/test_version.cpp
    integration/test_cli.cpp
    integration/test_importer.cpp
    integration/test_ledger.cpp
    integration/test_recurring_service.cpp
    integration/test_reports.cpp
    integration/test_rules_service.cpp
    integration/test_storage.cpp)
target_link_libraries(finance_tests PRIVATE
    finance_core finance_storage finance_app finance_cli finance_tui ftxui::ftxui
    Catch2::Catch2WithMain)
finance_configure_executable(finance_tests)
target_compile_definitions(finance_tests PRIVATE
    FINANCE_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")

# PRE_TEST: discover test cases when ctest runs, not as a post-build step.
catch_discover_tests(finance_tests DISCOVERY_MODE PRE_TEST)
