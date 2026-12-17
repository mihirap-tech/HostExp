#ifndef EXPENSE_H
#define EXPENSE_H

#include <string>
#include "models/Category.h"

// One expense entry. Uses COMPOSITION: an Expense "has a" Category.
class Expense {
private:
    int id;
    double amount;
    Category category;
    std::string date;          // YYYY-MM-DD
    std::string description;

public:
    Expense(int id, double amount, const Category& category,
            const std::string& date, const std::string& description = "");

    int getId() const;
    double getAmount() const;
    const Category& getCategory() const;
    const std::string& getDate() const;
    const std::string& getDescription() const;

    void setAmount(double newAmount);
    void setDescription(const std::string& newDescription);

    std::string toString() const;
};

#endif
