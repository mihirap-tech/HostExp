#ifndef LEDGERMANAGER_H
#define LEDGERMANAGER_H

#include <map>
#include <string>
#include <vector>
#include "managers/GroupManager.h"
#include "models/LedgerTypes.h"

class DatabaseManager;

// Tracks who paid for shared bills in a group, who has paid back whom, and who still owes what.
class LedgerManager {
private:
    DatabaseManager* db;
    std::string owner;
    const GroupManager& groups;
    std::vector<SharedExpense> expenses;
    std::vector<Settlement> settlements;
    std::map<std::string, std::string> me;   // group -> which member is the student
    int nextExpenseId;
    int nextSettlementId;

public:
    LedgerManager(DatabaseManager* db, const std::string& owner, const GroupManager& groups);

    // The shares usually come from GroupManager::splitExpense (equal or custom).
    int addSharedExpense(const std::string& group, const std::string& payer, double total,
                         const std::string& description, const std::string& date,
                         const std::map<std::string, double>& shares);
    bool deleteSharedExpense(int id);

    int addSettlement(const std::string& group, const std::string& from, const std::string& to,
                      double amount, const std::string& date);
    bool deleteSettlement(int id);

    void setMe(const std::string& group, const std::string& member);
    std::string getMe(const std::string& group) const;   // "" if not chosen yet

    std::vector<SharedExpense> expensesOf(const std::string& group) const;
    std::vector<Settlement> settlementsOf(const std::string& group) const;

    // member -> net amount. Positive = others owe them, negative = they owe others.
    std::map<std::string, double> netBalances(const std::string& group) const;
    // The fewest payments that clear every debt in the group.
    std::vector<Transfer> simplify(const std::string& group) const;
};

#endif
