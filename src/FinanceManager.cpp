#include "FinanceManager.h"
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>

void FinanceManager::addTransaction(const Transaction& t) {
    transactions.push_back(t);
}

void FinanceManager::listTransactions() const {
    if (transactions.empty()) {
        std::cout << "No transactions found.\n";
        return;
    }

    for (const auto& t : transactions) {
        t.display();
    }
}

double FinanceManager::calculateBalance() const {
    double balance = 0.0;
    for (const auto& t : transactions) {
        if (t.getType() == "Income") {
            balance += t.getAmount();
        } else {
            balance -= t.getAmount();
        }
    }
    return balance;
}

bool FinanceManager::saveToFile(const std::string& filename) const {
    std::ofstream file(filename);
    file << std::fixed << std::setprecision(2);
    for (const auto& t : transactions) {
        file << t.getType() << "," << t.getCategory() << "," << t.getAmount() << "," << t.getDate() << "\n";
    }
    file.close();
    return static_cast<bool>(file);
}

namespace {

// Parses "type,category,amount,date". The category may itself contain commas:
// it is everything between the first field and the last two.
bool parseLine(const std::string& line, std::string& type, std::string& category,
               double& amount, std::string& date) {
    const auto first = line.find(',');
    const auto last = line.rfind(',');
    if (first == std::string::npos || last == first) return false;
    const auto beforeLast = line.rfind(',', last - 1);
    if (beforeLast == first) return false;  // fewer than four fields

    type = Transaction::normalizeType(line.substr(0, first));
    category = line.substr(first + 1, beforeLast - first - 1);
    date = line.substr(last + 1);

    std::istringstream amountIn(line.substr(beforeLast + 1, last - beforeLast - 1));
    char extra;
    if (!(amountIn >> amount) || (amountIn >> extra)) return false;

    return !type.empty() && !date.empty();
}

} // namespace

LoadResult FinanceManager::loadFromFile(const std::string& filename) {
    transactions.clear();

    // A missing file is a normal first run; an existing unreadable one is not.
    std::error_code ec;
    if (!std::filesystem::exists(filename, ec) && !ec) return LoadResult::Ok;

    std::ifstream file(filename);
    if (!file) return LoadResult::Unreadable;

    LoadResult result = LoadResult::Ok;
    std::string line;
    int lineNumber = 0;
    while (std::getline(file, line)) {
        ++lineNumber;
        if (!line.empty() && line.back() == '\r') line.pop_back();  // CRLF files
        if (line.empty()) continue;

        std::string type, category, date;
        double amount;
        if (parseLine(line, type, category, amount, date)) {
            transactions.emplace_back(type, category, amount, date);
        } else {
            std::cerr << "Warning: skipping malformed line " << lineNumber
                      << " in " << filename << ": " << line << "\n";
            result = LoadResult::SkippedLines;
        }
    }
    return result;
}
