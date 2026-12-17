#include "managers/AnalyticsManager.h"
#include "utils/DateUtils.h"
#include <stdexcept>

AnalyticsManager::AnalyticsManager(const ExpenseManager& expenses) : expenses(expenses) {}

double AnalyticsManager::totalSpending() const {
    return expenses.getTotal();
}

std::map<std::string, double> AnalyticsManager::categoryTotals() const {
    std::map<std::string, double> totals;
    for (const Expense& e : expenses.getAll()) {
        totals[e.getCategory().getName()] += e.getAmount();
    }
    return totals;
}

std::map<std::string, double> AnalyticsManager::monthlyTotals() const {
    std::map<std::string, double> totals;
    for (const Expense& e : expenses.getAll()) {
        totals[DateUtils::monthOf(e.getDate())] += e.getAmount();
    }
    return totals;
}

MonthlySummary AnalyticsManager::monthlySummary(const std::string& month) const {
    if (!DateUtils::isValidMonth(month)) {
        throw std::invalid_argument("Invalid month (use YYYY-MM): " + month);
    }
    MonthlySummary s{month, 0.0, 0, {}, ""};
    for (const Expense& e : expenses.getAll()) {
        if (DateUtils::monthOf(e.getDate()) != month) continue;
        s.total += e.getAmount();
        s.count += 1;
        s.categoryTotals[e.getCategory().getName()] += e.getAmount();
    }
    double best = 0;
    for (const auto& pair : s.categoryTotals) {
        if (pair.second > best) {
            best = pair.second;
            s.topCategory = pair.first;
        }
    }
    return s;
}
