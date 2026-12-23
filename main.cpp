#include "FinanceManager.h"
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>

namespace {

// Prints a prompt and reads one line. Returns false at end of input.
bool promptLine(const std::string& prompt, std::string& out) {
    std::cout << prompt;
    return static_cast<bool>(std::getline(std::cin, out));
}

// Re-prompts until the whole line parses as a number. Returns false at end of input.
template <typename T>
bool promptNumber(const std::string& prompt, T& out) {
    std::string line;
    while (promptLine(prompt, line)) {
        std::istringstream in(line);
        T value;
        char extra;
        if (in >> value && !(in >> extra)) {
            out = value;
            return true;
        }
        std::cout << "Please enter a number.\n";
    }
    return false;
}

} // namespace

int main() {
    const std::string dataFile = "data.txt";
    const std::string backupFile = "data.txt.bak";

    FinanceManager manager;
    const LoadResult loadResult = manager.loadFromFile(dataFile);
    if (loadResult == LoadResult::Unreadable) {
        std::cerr << "Error: " << dataFile << " exists but could not be read. "
                     "Changes made in this session will NOT be saved.\n";
    } else if (loadResult == LoadResult::SkippedLines) {
        std::cerr << "Some lines could not be read. The original file will be kept as "
                  << backupFile << " when you save.\n";
    }

    while (true) {
        int choice;
        if (!promptNumber("\n1. Add Transaction\n2. List Transactions\n3. Show Balance\n4. Save & Exit\n> ", choice)) {
            std::cout << "\nEnd of input, saving.\n";
            break;
        }

        if (choice == 1) {
            std::string type, category, date;
            double amount = 0.0;
            bool gotInput = true;

            std::string rawType;
            while ((gotInput = promptLine("Type (Income/Expense): ", rawType)) &&
                   (type = Transaction::normalizeType(rawType)).empty()) {
                std::cout << "Please enter Income or Expense.\n";
            }
            gotInput = gotInput && promptLine("Category: ", category);
            while (gotInput && (gotInput = promptNumber("Amount: ", amount)) && amount <= 0) {
                std::cout << "Amount must be greater than 0.\n";
            }
            while (gotInput && (gotInput = promptLine("Date (YYYY-MM-DD): ", date)) &&
                   (date.empty() || date.find(',') != std::string::npos)) {
                std::cout << "Please enter a date without commas.\n";
            }

            if (!gotInput) {
                std::cout << "\nEnd of input, transaction discarded, saving.\n";
                break;
            }
            manager.addTransaction(Transaction(type, category, amount, date));
        } else if (choice == 2) {
            manager.listTransactions();
        } else if (choice == 3) {
            std::cout << "Current balance: " << std::fixed << std::setprecision(2) << manager.calculateBalance() << " EUR\n";
        } else if (choice == 4) {
            break;
        } else {
            std::cout << "Please choose 1-4.\n";
        }
    }

    if (loadResult == LoadResult::Unreadable) {
        std::cerr << "Not saving: " << dataFile << " could not be read at startup.\n";
        return 1;
    }
    if (loadResult == LoadResult::SkippedLines) {
        std::error_code ec;
        std::filesystem::copy_file(dataFile, backupFile,
                                   std::filesystem::copy_options::overwrite_existing, ec);
        if (ec) {
            std::cerr << "Not saving: could not back up " << dataFile << " (" << ec.message() << ").\n";
            return 1;
        }
    }
    if (!manager.saveToFile(dataFile)) {
        std::cerr << "Error: could not write " << dataFile << ".\n";
        return 1;
    }
    return 0;
}
