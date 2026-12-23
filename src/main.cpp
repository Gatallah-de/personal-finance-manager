#include <finance/cli/cli.hpp>

#ifdef _WIN32
#include <windows.h>
#endif

int main(int argc, char** argv) {
#ifdef _WIN32
    // Output is UTF-8 (box drawing, umlauts in payee names); tell the Windows console.
    SetConsoleOutputCP(CP_UTF8);
#endif
    return finance::cli::run_main(argc, argv);
}
