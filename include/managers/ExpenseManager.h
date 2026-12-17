#ifndef EXPENSEMANAGER_H
#define EXPENSEMANAGER_H

#include <string>
#include <vector>
#include "models/Expense.h"

class DatabaseManager;   // forward declaration (full definition only needed in the .cpp)

// Business logic for expenses.
// The vector is an in-memory copy; every change is also saved to the database
// (when a DatabaseManager is supplied) and the vector is loaded from it at startup.
class ExpenseManager {
private:
    std::vector<Expense> expenses;
    int nextId;
    DatabaseManager* db;     // nullptr = memory-only mode
    std::string owner;       // username that owns these expenses

public:
    explicit ExpenseManager(DatabaseManager* db = nullptr, const std::string& owner = "");

    // Returns the new expense's id.
    int addExpense(double amount, const std::string& categoryName,
                   const std::string& date, const std::string& description = "");

    bool deleteExpense(int id);   // false if id not found

    const std::vector<Expense>& getAll() const;
    std::vector<Expense> getByMonth(const std::string& month) const;   // "YYYY-MM"
    double getTotal() const;
    std::size_t count() const;
};

#endif
