#include "Transaction.h"
#include <iostream>

Transaction::Transaction(std::string type, std::string category, double amount, std::string date)
    : type(type), category(category), amount(amount), date(date) {}

void Transaction::display() const {
    std::cout << date << " | " << type << " | " << category << " | " << amount << " EUR\n";
}

std::string Transaction::getType() const { return type; }
std::string Transaction::getCategory() const { return category; }
double Transaction::getAmount() const { return amount; }
std::string Transaction::getDate() const { return date; }