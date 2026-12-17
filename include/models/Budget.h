#ifndef BUDGET_H
#define BUDGET_H

#include <string>

enum class BudgetPeriod { Daily, Weekly, Monthly };

std::string periodToString(BudgetPeriod period);

// A spending limit for one period.
class Budget {
private:
    BudgetPeriod period;
    double limit;

public:
    Budget(BudgetPeriod period, double limit);

    BudgetPeriod getPeriod() const;
    double getLimit() const;
    void setLimit(double newLimit);
};

#endif
