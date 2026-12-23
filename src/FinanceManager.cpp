#include "FinanceManager.h"
#include <fstream>
#include <iomanip>
#include <iostream>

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

void FinanceManager::saveToFile(const std::string& filename) const {
    std::ofstream file(filename);
    file << std::fixed << std::setprecision(2);
    for (const auto& t : transactions) {
        file << t.getType() << "," << t.getCategory() << "," << t.getAmount() << "," << t.getDate() << "\n";
    }
    file.close();
}

void FinanceManager::loadFromFile(const std::string& filename) {
    transactions.clear();
    std::ifstream file(filename);
    std::string type, category, date;
    double amount;

    while (std::getline(file, type, ',') &&
           std::getline(file, category, ',') &&
           (file >> amount) &&
           file.get() && std::getline(file, date)) {
        transactions.emplace_back(type, category, amount, date);
    }

    file.close();
}