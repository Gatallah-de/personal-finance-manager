#pragma once

namespace finance::cli {

/// Entry point shared by `main`: parses arguments and runs the requested command.
/// With no arguments it starts the terminal UI. Returns the process exit code.
int run(int argc, char** argv);

} // namespace finance::cli
