#ifndef APPDATA_H
#define APPDATA_H

#include <string>
#include "managers/ExpenseManager.h"
#include "managers/BudgetManager.h"
#include "managers/MessBillManager.h"
#include "managers/GroupManager.h"
#include "managers/LedgerManager.h"
#include "managers/SettingsManager.h"
#include "managers/AnalyticsManager.h"
#include "managers/ChatbotManager.h"

class DatabaseManager;

// One student's complete set of managers. ANY UI (console now, GUI later) creates
// one of these per logged-in student and calls the managers inside it.
struct AppData {
    ExpenseManager expenses;
    BudgetManager budget;
    MessBillManager mess;
    GroupManager groups;
    LedgerManager ledger;
    SettingsManager settings;
    AnalyticsManager analytics;
    ChatbotManager chatbot;

    // Each manager loads this student's saved data from the database on creation.
    AppData(DatabaseManager* db, const std::string& owner)
        : expenses(db, owner), budget(db, owner), mess(db, owner),
          groups(db, owner), ledger(db, owner, groups), settings(db, owner), analytics(expenses),
          chatbot(expenses, budget, mess, groups, ledger) {}

    AppData(const AppData&) = delete;              // analytics holds a reference -> no copying
    AppData& operator=(const AppData&) = delete;
};

#endif
