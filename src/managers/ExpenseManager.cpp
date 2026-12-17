#include "managers/ExpenseManager.h"
#include "managers/DatabaseManager.h"
#include "utils/DateUtils.h"
#include <algorithm>
#include <stdexcept>

ExpenseManager::ExpenseManager(DatabaseManager* db, const std::string& owner)
    : nextId(1), db(db), owner(owner) {
    if (db) {
        expenses = db->loadExpenses(owner);
        for (const Expense& e : expenses) {
            nextId = std::max(nextId, e.getId() + 1);   // continue after the highest saved id
        }
    }
}

int ExpenseManager::addExpense(double amount, const std::string& categoryName,
                               const std::string& date, const std::string& description) {
    // Expense/Category constructors validate everything; if they throw,
    // nothing is saved and nextId is not consumed.
    const std::string canonical = Category::canonicalName(categoryName);
    if (canonical.empty()) {
        std::string options;
        for (const std::string& name : Category::predefined()) {
            if (!options.empty()) options += ", ";
            options += name;
        }
        throw std::invalid_argument("Unknown category '" + categoryName + "'. Choose one of: " + options);
    }
    Expense e(nextId, amount, Category(canonical), date, description);
    if (db) db->insertExpense(owner, e);   // save first; if this throws, memory stays unchanged
    expenses.push_back(e);
    return nextId++;
}

bool ExpenseManager::deleteExpense(int id) {
    auto it = std::remove_if(expenses.begin(), expenses.end(),
                             [id](const Expense& e) { return e.getId() == id; });
    if (it == expenses.end()) return false;
    if (db) db->deleteExpense(owner, id);
    expenses.erase(it, expenses.end());
    return true;
}

const std::vector<Expense>& ExpenseManager::getAll() const { return expenses; }

std::vector<Expense> ExpenseManager::getByMonth(const std::string& month) const {
    if (!DateUtils::isValidMonth(month)) {
        throw std::invalid_argument("Invalid month (use YYYY-MM): " + month);
    }
    std::vector<Expense> result;
    for (const Expense& e : expenses) {
        if (DateUtils::monthOf(e.getDate()) == month) result.push_back(e);
    }
    return result;
}

double ExpenseManager::getTotal() const {
    double total = 0;
    for (const Expense& e : expenses) total += e.getAmount();
    return total;
}

std::size_t ExpenseManager::count() const { return expenses.size(); }
