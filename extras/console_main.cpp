// HostExp - console UI + PostgreSQL storage.
// This file is ONLY the presentation layer: it reads input, calls managers,
// and prints results. All rules/calculations live in the managers and models.

#include <iomanip>
#include <iostream>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "app/AppData.h"
#include "models/Category.h"
#include "models/Student.h"
#include "utils/DateUtils.h"
#include "utils/PasswordHasher.h"
#include "managers/DatabaseManager.h"
#include "managers/ExportManager.h"
#include "strategies/EqualSplit.h"
#include "strategies/CustomSplit.h"

// Thrown when input ends (Ctrl+D / Ctrl+Z) so the program can exit cleanly.
struct InputClosed {};

// ---------------------------------------------------------------------------
// Input helpers (validation of *typing*; business rules stay in the models)
// ---------------------------------------------------------------------------
std::string readLine(const std::string& prompt) {
    std::cout << prompt;
    std::string line;
    if (!std::getline(std::cin, line)) throw InputClosed();
    return line;
}

double readDouble(const std::string& prompt) {
    while (true) {
        std::string line = readLine(prompt);
        try {
            std::size_t pos = 0;
            double value = std::stod(line, &pos);
            if (pos == line.size()) return value;
        } catch (const std::exception&) {
        }
        std::cout << "  Please enter a valid number.\n";
    }
}

int readInt(const std::string& prompt) {
    while (true) {
        std::string line = readLine(prompt);
        try {
            std::size_t pos = 0;
            int value = std::stoi(line, &pos);
            if (pos == line.size()) return value;
        } catch (const std::exception&) {
        }
        std::cout << "  Please enter a whole number.\n";
    }
}

bool readYesNo(const std::string& prompt) {
    while (true) {
        std::string line = readLine(prompt + " (y/n): ");
        if (line == "y" || line == "Y") return true;
        if (line == "n" || line == "N") return false;
        std::cout << "  Please type y or n.\n";
    }
}

// Blank input = today's date.
std::string readDate(const std::string& prompt) {
    std::string d = readLine(prompt + " [YYYY-MM-DD, Enter = today]: ");
    return d.empty() ? DateUtils::today() : d;
}

// Blank input = current month.
std::string readMonth(const std::string& prompt) {
    std::string m = readLine(prompt + " [YYYY-MM, Enter = this month]: ");
    return m.empty() ? DateUtils::monthOf(DateUtils::today()) : m;
}

// Shows the fixed category list and returns the one the user picks.
std::string readCategory() {
    const std::vector<std::string>& list = Category::predefined();
    std::cout << "  Categories:\n";
    for (std::size_t i = 0; i < list.size(); ++i) {
        std::cout << "   " << (i + 1) << ". " << list[i] << "\n";
    }
    while (true) {
        int choice = readInt("Choose category (1-" + std::to_string(list.size()) + "): ");
        if (choice >= 1 && choice <= static_cast<int>(list.size())) {
            return list[static_cast<std::size_t>(choice - 1)];
        }
        std::cout << "  Please choose a number from the list.\n";
    }
}

BudgetPeriod readPeriod() {
    while (true) {
        int c = readInt("Period (1 = Daily, 2 = Weekly, 3 = Monthly): ");
        if (c == 1) return BudgetPeriod::Daily;
        if (c == 2) return BudgetPeriod::Weekly;
        if (c == 3) return BudgetPeriod::Monthly;
        std::cout << "  Choose 1, 2 or 3.\n";
    }
}

// ---------------------------------------------------------------------------
// Display helpers
// ---------------------------------------------------------------------------
void printMoney(double amount) {
    std::cout << "Rs " << std::fixed << std::setprecision(2) << amount;
}

void printBudgetStatus(const BudgetStatus& s) {
    std::cout << "  " << std::left << std::setw(8) << periodToString(s.period) << std::right
              << " limit: "; printMoney(s.limit);
    std::cout << " | spent: "; printMoney(s.spent);
    std::cout << " | remaining: "; printMoney(s.remaining);
    std::cout << " | " << BudgetManager::levelToString(s.level) << "\n";
}

// After every new expense, warn about any budget that is near/over.
void printBudgetWarnings(const AppData& data) {
    const BudgetPeriod periods[] = {BudgetPeriod::Daily, BudgetPeriod::Weekly, BudgetPeriod::Monthly};
    for (BudgetPeriod p : periods) {
        if (!data.budget.hasBudget(p)) continue;
        BudgetStatus s = data.budget.checkStatus(p, data.expenses.getAll(), DateUtils::today());
        if (s.level == BudgetLevel::Near) {
            std::cout << "  WARNING: you are close to your " << periodToString(p) << " budget!\n";
        } else if (s.level == BudgetLevel::Over) {
            std::cout << "  WARNING: you have EXCEEDED your " << periodToString(p) << " budget!\n";
        }
    }
}

// ---------------------------------------------------------------------------
// Menu actions (each one: read input -> call manager -> print result)
// ---------------------------------------------------------------------------
void addExpenseAction(AppData& data) {
    double amount = readDouble("Amount (Rs): ");
    std::string category = readCategory();
    std::string date = readDate("Date");
    std::string description = readLine("Description (optional): ");

    int id = data.expenses.addExpense(amount, category, date, description);
    std::cout << "  Expense added with id #" << id << ".\n";
    printBudgetWarnings(data);
}

void viewExpensesAction(const AppData& data) {
    const std::vector<Expense>& all = data.expenses.getAll();
    if (all.empty()) {
        std::cout << "  No expenses recorded yet.\n";
        return;
    }
    for (const Expense& e : all) std::cout << "  " << e.toString() << "\n";
    std::cout << "  Total: "; printMoney(data.expenses.getTotal()); std::cout << "\n";
}

void deleteExpenseAction(AppData& data) {
    int id = readInt("Expense id to delete: ");
    if (data.expenses.deleteExpense(id)) {
        std::cout << "  Expense #" << id << " deleted. New total: ";
        printMoney(data.expenses.getTotal());
        std::cout << "\n";
    } else {
        std::cout << "  No expense with id #" << id << ".\n";
    }
}

void setBudgetAction(AppData& data) {
    BudgetPeriod p = readPeriod();
    double limit = readDouble("Limit (Rs): ");
    data.budget.setBudget(p, limit);
    std::cout << "  " << periodToString(p) << " budget set.\n";
}

void checkBudgetAction(const AppData& data) {
    const BudgetPeriod periods[] = {BudgetPeriod::Daily, BudgetPeriod::Weekly, BudgetPeriod::Monthly};
    bool any = false;
    for (BudgetPeriod p : periods) {
        if (!data.budget.hasBudget(p)) continue;
        any = true;
        printBudgetStatus(data.budget.checkStatus(p, data.expenses.getAll(), DateUtils::today()));
    }
    if (!any) std::cout << "  No budgets set yet. Use option 4.\n";
}

void setMessRatesAction(AppData& data) {
    double lunch = readDouble("Lunch rate (Rs): ");
    double dinner = readDouble("Dinner rate (Rs): ");
    data.mess.setRates(lunch, dinner);
    std::cout << "  Rates updated.\n";
}

void markAttendanceAction(AppData& data) {
    std::string date = readDate("Date");
    bool lunch = readYesNo("Had lunch?");
    bool dinner = readYesNo("Had dinner?");
    data.mess.markAttendance(date, lunch, dinner);
    std::cout << "  Attendance saved for " << date << ".\n";
}

void viewMessBillAction(const AppData& data) {
    std::string month = readMonth("Month");
    MessBill bill = data.mess.calculateBill(month);
    std::cout << "  --- Mess bill for " << month << " ---\n" << bill.toString() << "\n";
}

void createGroupAction(AppData& data) {
    std::string name = readLine("Group name: ");
    data.groups.createGroup(name);
    std::cout << "  Group '" << name << "' created.\n";
}

void addMemberAction(AppData& data) {
    std::string group = readLine("Group name: ");
    std::string member = readLine("Member name: ");
    data.groups.addMember(group, member);
    std::cout << "  " << member << " added to '" << group << "'.\n";
}

void splitAction(const AppData& data) {
    std::string groupName = readLine("Group name: ");
    const Group& group = data.groups.getGroup(groupName);   // throws if missing
    if (group.memberCount() == 0) {
        std::cout << "  This group has no members yet.\n";
        return;
    }

    double total = readDouble("Total amount to split (Rs): ");
    int mode = readInt("Split type (1 = Equal, 2 = Custom): ");

    std::map<std::string, double> shares;
    if (mode == 1) {
        EqualSplit strategy;
        shares = data.groups.splitExpense(groupName, total, strategy);
    } else if (mode == 2) {
        std::map<std::string, double> amounts;
        for (const Member& m : group.getMembers()) {
            amounts[m.getName()] = readDouble("  Amount for " + m.getName() + " (Rs): ");
        }
        CustomSplit strategy(amounts);
        shares = data.groups.splitExpense(groupName, total, strategy);
    } else {
        std::cout << "  Invalid split type.\n";
        return;
    }

    std::cout << "  --- Split result ---\n";
    for (const auto& pair : shares) {
        std::cout << "  " << std::left << std::setw(15) << pair.first << std::right;
        printMoney(pair.second);
        std::cout << "\n";
    }
}

void analyticsAction(const AppData& data) {
    std::cout << "  Total spending (all time): ";
    printMoney(data.analytics.totalSpending());
    std::cout << "\n";

    auto cats = data.analytics.categoryTotals();
    if (cats.empty()) {
        std::cout << "  No expenses recorded yet.\n";
    } else {
        std::cout << "  Category-wise (all time):\n";
        for (const auto& pair : cats) {
            std::cout << "    " << std::left << std::setw(15) << pair.first << std::right;
            printMoney(pair.second);
            std::cout << "\n";
        }
    }

    std::string month = readMonth("Month for monthly summary");
    MonthlySummary s = data.analytics.monthlySummary(month);
    std::cout << "  --- Summary for " << s.month << " ---\n";
    if (s.count == 0) {
        std::cout << "  No expenses in this month.\n";
        return;
    }
    std::cout << "  Expenses: " << s.count << " | Total: "; printMoney(s.total); std::cout << "\n";
    std::cout << "  Top category: " << s.topCategory << "\n";
    for (const auto& pair : s.categoryTotals) {
        std::cout << "    " << std::left << std::setw(15) << pair.first << std::right;
        printMoney(pair.second);
        std::cout << "\n";
    }
}

void exportExpensesAction(const AppData& data, const std::string& username) {
    std::string path = readLine("File name [Enter = " + username + "_expenses.csv]: ");
    if (path.empty()) path = username + "_expenses.csv";
    ExportManager::exportExpensesCsv(path, data.expenses.getAll());
    std::cout << "  Saved " << data.expenses.count() << " expense(s) to " << path << "\n";
}

void exportSummaryAction(const AppData& data, const std::string& username) {
    std::string month = readMonth("Month");
    MonthlySummary s = data.analytics.monthlySummary(month);
    std::string path = readLine("File name [Enter = " + username + "_summary_" + month + ".csv]: ");
    if (path.empty()) path = username + "_summary_" + month + ".csv";
    ExportManager::exportMonthlySummaryCsv(path, s);
    std::cout << "  Summary for " << month << " saved to " << path << "\n";
}

void printMenu(const User& user) {
    std::cout << "\n===== HostExp - " << user.describe() << " =====\n"
              << " 1. Add expense\n"
              << " 2. View expenses\n"
              << " 3. Delete expense\n"
              << " 4. Set budget\n"
              << " 5. Check budget status\n"
              << " 6. Set mess rates\n"
              << " 7. Mark mess attendance\n"
              << " 8. View mess bill\n"
              << " 9. Create group\n"
              << "10. Add member to group\n"
              << "11. Split an expense\n"
              << "12. Analytics\n"
              << "13. Export expenses to CSV\n"
              << "14. Export monthly summary to CSV\n"
              << " 0. Logout\n";
}

// ---------------------------------------------------------------------------
// Session: the logged-in student's menu loop
// ---------------------------------------------------------------------------
void runSession(const User& user, AppData& data) {
    while (true) {
        printMenu(user);
        int choice = readInt("Choose: ");
        if (choice == 0) {
            std::cout << "Logged out.\n";
            return;
        }
        try {
            switch (choice) {
                case 1:  addExpenseAction(data); break;
                case 2:  viewExpensesAction(data); break;
                case 3:  deleteExpenseAction(data); break;
                case 4:  setBudgetAction(data); break;
                case 5:  checkBudgetAction(data); break;
                case 6:  setMessRatesAction(data); break;
                case 7:  markAttendanceAction(data); break;
                case 8:  viewMessBillAction(data); break;
                case 9:  createGroupAction(data); break;
                case 10: addMemberAction(data); break;
                case 11: splitAction(data); break;
                case 12: analyticsAction(data); break;
                case 13: exportExpensesAction(data, user.getUsername()); break;
                case 14: exportSummaryAction(data, user.getUsername()); break;
                default: std::cout << "  Invalid option.\n";
            }
        } catch (const std::exception& e) {
            std::cout << "  Error: " << e.what() << "\n";
        }
    }
}

// ---------------------------------------------------------------------------
// Register / login
// ---------------------------------------------------------------------------
using StudentMap = std::map<std::string, std::unique_ptr<Student>>;
using DataMap = std::map<std::string, std::unique_ptr<AppData>>;

void registerStudent(DatabaseManager& db, StudentMap& students, DataMap& store) {
    std::string name = readLine("Full name: ");
    std::string username = readLine("Username: ");
    if (students.count(username)) {
        std::cout << "  That username is already taken.\n";
        return;
    }
    std::string password = readLine("Password (min 4 chars): ");
    std::string roll = readLine("Roll number: ");
    std::string room = readLine("Room number: ");

    // 1) build the object (validates every field)  2) save to DB  3) keep in memory
    auto student = std::make_unique<Student>(name, username, password, roll, room);
    db.insertStudent(StudentRecord{name, username, student->getPasswordHash(), roll, room});
    students[username] = std::move(student);
    store[username] = std::make_unique<AppData>(&db, username);
    std::cout << "  Registered! You can log in now.\n";
}

int main() {
    try {
        // Declared in this order on purpose: the database must outlive the maps below.
        DatabaseManager db(DatabaseManager::connectionUrlFromEnv());
        StudentMap students;
        DataMap store;

        // Load every saved student (and, through AppData, all of their saved data).
        for (const StudentRecord& r : db.loadStudents()) {
            auto student = std::make_unique<Student>(r.name, r.username, r.password,
                                                     r.rollNo, r.roomNo);
            if (!PasswordHasher::isHash(r.password)) {
                db.updatePassword(r.username, student->getPasswordHash());
            }
            students[r.username] = std::move(student);
            store[r.username] = std::make_unique<AppData>(&db, r.username);
        }

        std::cout << "=== HostExp - Hostel Expense Manager ===\n"
                  << "(Data is saved in PostgreSQL)\n"
                  << students.size() << " student(s) loaded.\n";

        try {
            while (true) {
                std::cout << "\n1. Register\n2. Login\n0. Exit\n";
                int choice = readInt("Choose: ");

                if (choice == 0) break;

                try {
                    if (choice == 1) {
                        registerStudent(db, students, store);
                    } else if (choice == 2) {
                        std::string username = readLine("Username: ");
                        std::string password = readLine("Password: ");
                        auto it = students.find(username);
                        if (it == students.end() || !it->second->checkPassword(password)) {
                            std::cout << "  Wrong username or password.\n";
                            continue;
                        }
                        runSession(*it->second, *store[username]);
                    } else {
                        std::cout << "  Invalid option.\n";
                    }
                } catch (const std::exception& e) {
                    std::cout << "  Error: " << e.what() << "\n";
                }
            }
        } catch (const InputClosed&) {
            std::cout << "\n(input closed)\n";
        }
    } catch (const std::exception& e) {
        std::cout << "Startup error: " << e.what() << "\n"
                  << "Make sure DATABASE_URL is set to a valid PostgreSQL connection string.\n";
        return 1;
    }

    std::cout << "Goodbye!\n";
    return 0;
}
