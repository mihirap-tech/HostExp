#ifndef ANALYTICSMANAGER_H
#define ANALYTICSMANAGER_H

#include <map>
#include <string>
#include "managers/ExpenseManager.h"

struct MonthlySummary {
    std::string month;
    double total;
    int count;
    std::map<std::string, double> categoryTotals;
    std::string topCategory;   // empty if there are no expenses
};

// Read-only reporting on top of ExpenseManager (ASSOCIATION: it uses, but does not own, it).
class AnalyticsManager {
private:
    const ExpenseManager& expenses;

public:
    explicit AnalyticsManager(const ExpenseManager& expenses);

    double totalSpending() const;
    std::map<std::string, double> categoryTotals() const;
    std::map<std::string, double> monthlyTotals() const;     // "YYYY-MM" -> total
    MonthlySummary monthlySummary(const std::string& month) const;
};

#endif
