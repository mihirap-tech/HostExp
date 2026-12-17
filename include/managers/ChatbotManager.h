#ifndef CHATBOTMANAGER_H
#define CHATBOTMANAGER_H

#include <map>
#include <string>
#include <vector>
#include "managers/BudgetManager.h"
#include "managers/ExpenseManager.h"
#include "managers/GroupManager.h"
#include "managers/LedgerManager.h"
#include "managers/MessBillManager.h"

// A snapshot of the current month, calculated from the student's real data.
struct MonthSnapshot {
    std::string month;
    int day = 0;
    int daysInMonth = 0;
    int daysLeft = 0;
    double spent = 0;
    bool hasLimit = false;
    double limit = 0;           // monthly budget, or monthly allowance if no budget is set
    double remaining = 0;
    double perDay = 0;          // average spent per day so far
    double projected = 0;       // spending by month end at the current pace
    double safePerDay = 0;      // what can be spent per remaining day to stay within the limit
    std::map<std::string, double> byCategory;
    std::string topCategory;
    double topShare = 0;        // 0..1
    double messBill = 0;
    double allowance = 0;
};

struct ChatReply {
    std::string text;
    std::vector<std::string> suggestions;   // clickable follow-ups
};

// Built-in budget buddy. Understands about 50 kinds of questions (even when worded differently),
// answers from the student's own records, and talks like a friend. No internet, no AI service.
class ChatbotManager {
private:
    const ExpenseManager& expenses;
    const BudgetManager& budget;
    const MessBillManager& mess;
    const GroupManager& groups;
    const LedgerManager& ledger;

public:
    ChatbotManager(const ExpenseManager& expenses, const BudgetManager& budget,
                   const MessBillManager& mess, const GroupManager& groups,
                   const LedgerManager& ledger);

    MonthSnapshot snapshot(const std::string& today) const;
    ChatReply reply(const std::string& message, const std::string& today) const;
};

#endif
