#include "models/Budget.h"
#include <cmath>
#include <stdexcept>

std::string periodToString(BudgetPeriod period) {
    switch (period) {
        case BudgetPeriod::Daily:   return "Daily";
        case BudgetPeriod::Weekly:  return "Weekly";
        case BudgetPeriod::Monthly: return "Monthly";
    }
    return "Unknown";
}

Budget::Budget(BudgetPeriod period, double limit) : period(period), limit(0) {
    setLimit(limit);
}

BudgetPeriod Budget::getPeriod() const { return period; }
double Budget::getLimit() const { return limit; }

void Budget::setLimit(double newLimit) {
    if (!std::isfinite(newLimit) || newLimit <= 0) {
        throw std::invalid_argument("Budget limit must be greater than 0.");
    }
    limit = newLimit;
}
