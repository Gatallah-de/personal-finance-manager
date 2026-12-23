#ifndef FINANCEMANAGER_H
#define FINANCEMANAGER_H

#include "Transaction.h"
#include <vector>
#include <string>

enum class LoadResult {
    Ok,          // file read completely (or did not exist yet)
    SkippedLines,// some malformed lines were skipped; the file must not be overwritten blindly
    Unreadable   // file exists but could not be opened
};

class FinanceManager {
private:
    std::vector<Transaction> transactions;

public:
    void addTransaction(const Transaction& t);
    void listTransactions() const;
    double calculateBalance() const;
    bool saveToFile(const std::string& filename) const;
    LoadResult loadFromFile(const std::string& filename);
};

#endif
