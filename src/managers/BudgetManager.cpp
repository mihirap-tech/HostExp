#include "managers/BudgetManager.h"
#include "managers/DatabaseManager.h"
#include "utils/DateUtils.h"
#include <cmath>
#include <stdexcept>

BudgetManager::BudgetManager(DatabaseManager* db, const std::string& owner)
    : db(db), owner(owner), allowance(0) {
    if (db) {
        db->loadAllowance(owner, allowance);
        for (const Budget& b : db->loadBudgets(owner)) {
            budgets.insert_or_assign(b.getPeriod(), b);
        }
    }
}

void BudgetManager::setBudget(BudgetPeriod period, double limit) {
    Budget b(period, limit);                 // Budget validates the limit
    if (db) db->saveBudget(owner, b);        // save first; if this throws, memory stays unchanged
    budgets.insert_or_assign(period, b);
}

double BudgetManager::getLimit(BudgetPeriod period) const {
    auto it = budgets.find(period);
    return it == budgets.end() ? 0.0 : it->second.getLimit();
}

void BudgetManager::setMonthlyAllowance(double amount) {
    if (!std::isfinite(amount) || amount < 0) {
        throw std::invalid_argument("Allowance cannot be negative.");
    }
    if (db) db->saveAllowance(owner, amount);
    allowance = amount;
}

double BudgetManager::getMonthlyAllowance() const { return allowance; }

bool BudgetManager::hasBudget(BudgetPeriod period) const {
    return budgets.find(period) != budgets.end();
}

double BudgetManager::spentInPeriod(BudgetPeriod period, const std::vector<Expense>& expenses,
                                    const std::string& refDate) const {
    const long ref = DateUtils::toDays(refDate);   // throws on a bad date
    double spent = 0;
    for (const Expense& e : expenses) {
        bool inPeriod = false;
        switch (period) {
            case BudgetPeriod::Daily:
                inPeriod = (e.getDate() == refDate);
                break;
            case BudgetPeriod::Weekly: {
                long diff = ref - DateUtils::toDays(e.getDate());
                inPeriod = (diff >= 0 && diff <= 6);
                break;
            }
            case BudgetPeriod::Monthly:
                inPeriod = (DateUtils::monthOf(e.getDate()) == DateUtils::monthOf(refDate));
                break;
        }
        if (inPeriod) spent += e.getAmount();
    }
    return spent;
}

BudgetStatus BudgetManager::checkStatus(BudgetPeriod period, const std::vector<Expense>& expenses,
                                        const std::string& refDate) const {
    auto it = budgets.find(period);
    if (it == budgets.end()) {
        throw std::runtime_error("No " + periodToString(period) + " budget has been set.");
    }

    const double limit = it->second.getLimit();
    const double spent = spentInPeriod(period, expenses, refDate);

    BudgetLevel level = BudgetLevel::Safe;
    if (spent > limit) level = BudgetLevel::Over;
    else if (spent >= limit * NEAR_THRESHOLD) level = BudgetLevel::Near;

    return BudgetStatus{period, limit, spent, limit - spent, level};
}

std::string BudgetManager::levelToString(BudgetLevel level) {
    switch (level) {
        case BudgetLevel::Safe: return "SAFE";
        case BudgetLevel::Near: return "NEAR LIMIT";
        case BudgetLevel::Over: return "OVER BUDGET";
    }
    return "UNKNOWN";
}
