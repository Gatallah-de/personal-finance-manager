# Layering (see docs/architecture.md):
#   core     pure domain logic, no I/O
#   storage  SQLite wrapper, migrations, repositories       -> core
#   app      use cases / services                            -> core, storage
#   cli, tui front ends                                      -> app

include(EmbedMigrations)
finance_embed_migrations(${CMAKE_CURRENT_BINARY_DIR}/generated/migrations_embedded.cpp)

add_library(finance_core STATIC
    core/csv_reader.cpp
    core/csv_writer.cpp
    core/date.cpp
    core/encoding.cpp
    core/iban.cpp
    core/import_profile.cpp
    core/money.cpp
    core/payee.cpp
    core/recurring.cpp
    core/rules.cpp
    core/sha256.cpp
    core/statement.cpp
    core/text.cpp
    core/types.cpp
    core/version.cpp)
target_include_directories(finance_core PUBLIC core/include)
target_compile_definitions(finance_core PRIVATE FINANCE_VERSION="${PROJECT_VERSION}")
finance_set_warnings(finance_core)

add_library(finance_storage STATIC
    storage/account_repository.cpp
    storage/category_repository.cpp
    storage/database.cpp
    storage/import_repository.cpp
    storage/migrations.cpp
    storage/recurring_repository.cpp
    storage/report_repository.cpp
    storage/rule_repository.cpp
    storage/settings_repository.cpp
    storage/sqlite_info.cpp
    storage/transaction_repository.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/generated/migrations_embedded.cpp)
target_include_directories(finance_storage
    PUBLIC storage/include
    PRIVATE storage)
target_link_libraries(finance_storage PUBLIC finance_core PRIVATE SQLite::SQLite3)
finance_set_warnings(finance_storage)

add_library(finance_app STATIC
    app/categorizer.cpp
    app/config.cpp
    app/importer.cpp
    app/ledger.cpp
    app/open.cpp
    app/paths.cpp
    app/recurring.cpp
    app/reports.cpp
    app/rules.cpp)
target_include_directories(finance_app PUBLIC app/include)
target_link_libraries(finance_app PUBLIC finance_core finance_storage)
finance_set_warnings(finance_app)

add_library(finance_tui STATIC tui/app.cpp tui/models.cpp)
target_include_directories(finance_tui PUBLIC tui/include)
target_link_libraries(finance_tui PUBLIC finance_app PRIVATE ftxui::ftxui)
finance_set_warnings(finance_tui)

add_library(finance_cli STATIC
    cli/cli.cpp
    cli/commands_accounts.cpp
    cli/commands_import.cpp
    cli/commands_recurring.cpp
    cli/commands_reports.cpp
    cli/commands_rules.cpp
    cli/commands_transactions.cpp
    cli/table.cpp)
target_include_directories(finance_cli PUBLIC cli/include)
target_link_libraries(finance_cli
    PUBLIC finance_core
    PRIVATE finance_app finance_tui CLI11::CLI11)
finance_set_warnings(finance_cli)

add_executable(finance main.cpp)
target_link_libraries(finance PRIVATE finance_cli)
finance_configure_executable(finance)
