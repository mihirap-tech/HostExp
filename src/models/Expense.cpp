#include "models/Expense.h"
#include "utils/DateUtils.h"
#include <cmath>
#include <iomanip>
#include <sstream>
#include <stdexcept>

Expense::Expense(int id, double amount, const Category& category,
                 const std::string& date, const std::string& description)
    : id(id), amount(0), category(category), date(date), description(description) {
    setAmount(amount);   // validation lives in one place
    if (!DateUtils::isValid(date)) {
        throw std::invalid_argument("Invalid date (use YYYY-MM-DD): " + date);
    }
}

int Expense::getId() const { return id; }
double Expense::getAmount() const { return amount; }
const Category& Expense::getCategory() const { return category; }
const std::string& Expense::getDate() const { return date; }
const std::string& Expense::getDescription() const { return description; }

void Expense::setAmount(double newAmount) {
    if (!std::isfinite(newAmount) || newAmount <= 0) {
        throw std::invalid_argument("Amount must be greater than 0.");
    }
    amount = newAmount;
}

void Expense::setDescription(const std::string& newDescription) {
    description = newDescription;
}

std::string Expense::toString() const {
    std::ostringstream out;
    out << "[#" << id << "] " << date << " | " << category.toString()
        << " | Rs " << std::fixed << std::setprecision(2) << amount;
    if (!description.empty()) out << " | " << description;
    return out.str();
}
