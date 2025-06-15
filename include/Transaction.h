#ifndef TRANSACTION_H
#define TRANSACTION_H

#include <string>

class Transaction {
private:
    std::string type;
    std::string category;
    double amount;
    std::string date;

public:
    Transaction(std::string type, std::string category, double amount, std::string date);
    void display() const;
    std::string getType() const;
    std::string getCategory() const;
    double getAmount() const;
    std::string getDate() const;
};

#endif