#ifndef EXPENSEPARSER_H
#define EXPENSEPARSER_H

#include <string>

// What the parser understood from a sentence like "spent 120 on lunch yesterday".
struct ParsedExpense {
    bool ok = false;            // true when an amount was found
    double amount = 0;
    std::string category;       // always one of Category::predefined()
    std::string date;           // YYYY-MM-DD
    std::string description;
};

// Rule-based natural language understanding (no internet, no AI service).
class ExpenseParser {
public:
    // today = "YYYY-MM-DD", used for "today", "yesterday", "3 days ago", weekdays.
    static ParsedExpense parse(const std::string& text, const std::string& today);

    // Looks for category keywords (lunch, pen, laundry, ...). Returns "" if none found.
    static std::string guessCategory(const std::string& text);
};

#endif
