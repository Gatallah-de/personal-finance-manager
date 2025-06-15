#include "FinanceManager.h"
#include <iostream>

int main() {
    FinanceManager manager;
    manager.loadFromFile("data.txt");

    int choice;
    do {
        std::cout << "\n1. Add Transaction\n2. List Transactions\n3. Show Balance\n4. Save & Exit\n> ";
        std::cin >> choice;
        std::cin.ignore();

        if (choice == 1) {
            std::string type, category, date;
            double amount;
            std::cout << "Type (Income/Expense): ";
            std::getline(std::cin, type);
            std::cout << "Category: ";
            std::getline(std::cin, category);
            std::cout << "Amount: ";
            std::cin >> amount;
            std::cin.ignore();
            std::cout << "Date (YYYY-MM-DD): ";
            std::getline(std::cin, date);
            manager.addTransaction(Transaction(type, category, amount, date));
        } else if (choice == 2) {
            manager.listTransactions();
        } else if (choice == 3) {
            std::cout << "Current balance: " << manager.calculateBalance() << " EUR\n";
        }
    } while (choice != 4);

    manager.saveToFile("data.txt");
    return 0;
}