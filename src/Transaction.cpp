#include "Transaction.h"
#include <cctype>
#include <iomanip>
#include <iostream>

Transaction::Transaction(std::string type, std::string category, double amount, std::string date)
    : type(type), category(category), amount(amount), date(date) {}

void Transaction::display() const {
    std::cout << date << " | " << type << " | " << category << " | " << std::fixed << std::setprecision(2) << amount << " EUR\n";
}

std::string Transaction::getType() const { return type; }
std::string Transaction::getCategory() const { return category; }
double Transaction::getAmount() const { return amount; }
std::string Transaction::getDate() const { return date; }

std::string Transaction::normalizeType(const std::string& input) {
    std::string lower;
    for (unsigned char c : input) {
        if (!std::isspace(c)) lower += static_cast<char>(std::tolower(c));
    }
    if (lower == "income" || lower == "1") return "Income";
    if (lower == "expense" || lower == "2") return "Expense";
    return "";
}
