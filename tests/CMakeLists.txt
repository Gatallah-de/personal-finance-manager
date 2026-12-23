include(Catch)

add_executable(finance_tests
    unit/test_core_misc.cpp
    unit/test_money.cpp
    unit/test_paths.cpp
    unit/test_sqlite.cpp
    unit/test_tui.cpp
    unit/test_version.cpp
    integration/test_cli.cpp
    integration/test_ledger.cpp
    integration/test_storage.cpp)
target_link_libraries(finance_tests PRIVATE
    finance_core finance_storage finance_app finance_cli finance_tui Catch2::Catch2WithMain)
finance_configure_executable(finance_tests)

# PRE_TEST: discover test cases when ctest runs, not as a post-build step.
catch_discover_tests(finance_tests DISCOVERY_MODE PRE_TEST)
