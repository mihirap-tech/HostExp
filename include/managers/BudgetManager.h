#ifndef BUDGETMANAGER_H
#define BUDGETMANAGER_H

#include <map>
#include <string>
#include <vector>
#include "models/Budget.h"
#include "models/Expense.h"

class DatabaseManager;   // forward declaration

enum class BudgetLevel { Safe, Near, Over };

// Everything the UI needs to display a budget check.
struct BudgetStatus {
    BudgetPeriod period;
    double limit;
    double spent;
    double remaining;     // can be negative when over budget
    BudgetLevel level;
};

class BudgetManager {
private:
    std::map<BudgetPeriod, Budget> budgets;
    DatabaseManager* db;     // nullptr = memory-only mode
    std::string owner;       // username that owns these budgets
    double allowance;        // monthly allowance (0 = not set)
    static constexpr double NEAR_THRESHOLD = 0.8;   // 80% of limit = "near"

    double spentInPeriod(BudgetPeriod period, const std::vector<Expense>& expenses,
                         const std::string& refDate) const;

public:
    explicit BudgetManager(DatabaseManager* db = nullptr, const std::string& owner = "");

    void setBudget(BudgetPeriod period, double limit);
    bool hasBudget(BudgetPeriod period) const;
    double getLimit(BudgetPeriod period) const;   // 0 if no budget set

    // The money the student receives each month (used by the budget planner / chatbot).
    void setMonthlyAllowance(double amount);
    double getMonthlyAllowance() const;

    // refDate = "today" (YYYY-MM-DD). Daily = that day, Weekly = last 7 days
    // ending on that day, Monthly = the calendar month of that day.
    BudgetStatus checkStatus(BudgetPeriod period, const std::vector<Expense>& expenses,
                             const std::string& refDate) const;

    static std::string levelToString(BudgetLevel level);
};

#endif
