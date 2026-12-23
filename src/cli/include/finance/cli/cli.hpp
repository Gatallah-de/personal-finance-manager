#pragma once

#include <ostream>
#include <string>
#include <vector>

namespace finance::cli {

/// Runs the program with the given arguments (without the program name, UTF-8 encoded).
/// With no subcommand it starts the terminal UI if `interactive` (stdin and stdout are a
/// terminal), else it prints a short hint. Returns the process exit code:
/// 0 success, 1 invalid input or unknown names, 2 database or system error,
/// other non-zero values for command-line syntax errors.
int run(const std::vector<std::string>& args, std::ostream& out, std::ostream& err,
        bool interactive = false);

/// `main` helper: converts argv to UTF-8 (on Windows, from the wide command line) and runs.
int run_main(int argc, char** argv);

} // namespace finance::cli
