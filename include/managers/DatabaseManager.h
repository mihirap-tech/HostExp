#ifndef DATABASEMANAGER_H
#define DATABASEMANAGER_H

#include <cstddef>
#include <map>
#include <mutex>
#include <string>
#include <vector>
#include "models/Attendance.h"
#include "models/Budget.h"
#include "models/Expense.h"
#include "models/Group.h"
#include "models/LedgerTypes.h"

struct pg_conn;   // forward declaration: only DatabaseManager.cpp needs libpq-fe.h

// Data of a registered student (password holds a salted PasswordHasher hash).
struct StudentRecord {
    std::string name;
    std::string username;
    std::string password;
    std::string rollNo;
    std::string roomNo;
};

// The ONLY class that talks to PostgreSQL (via libpq). Managers call it; the UI never does.
// Thread-safe: maintains an internal pool of PGconn connections checked out per operation.
class DatabaseManager {
private:
    std::string connInfo;
    mutable std::mutex poolMutex;
    std::vector<pg_conn*> idlePool;
    static constexpr std::size_t MAX_POOL_SIZE = 8;

    void createTables();

public:
    explicit DatabaseManager(const std::string& connectionUrl);
    ~DatabaseManager();

    DatabaseManager(const DatabaseManager&) = delete;
    DatabaseManager& operator=(const DatabaseManager&) = delete;

    // Resolves DATABASE_URL from the process environment (or local .env if unset).
    // Throws std::runtime_error if DATABASE_URL is missing or empty.
    static std::string connectionUrlFromEnv();

    // ---- students ----
    void insertStudent(const StudentRecord& s);
    std::vector<StudentRecord> loadStudents();
    void updatePassword(const std::string& username, const std::string& passwordHash);

    // ---- account recovery (security question; the answer is stored as a salted hash) ----
    void saveRecovery(const std::string& owner, const std::string& question,
                      const std::string& salt, const std::string& answerHash);
    bool loadRecovery(const std::string& owner, std::string& question,
                      std::string& salt, std::string& answerHash);

    // ---- permission to use the AI assistant ----
    void saveAiConsent(const std::string& owner, bool allowed);
    bool loadAiConsent(const std::string& owner, bool& allowed);

    // ---- expenses (owner = student's username) ----
    void insertExpense(const std::string& owner, const Expense& e);
    bool deleteExpense(const std::string& owner, int id);
    std::vector<Expense> loadExpenses(const std::string& owner);

    // ---- budgets ----
    void saveBudget(const std::string& owner, const Budget& b);
    std::vector<Budget> loadBudgets(const std::string& owner);

    // ---- mess ----
    void saveMessRates(const std::string& owner, double lunchRate, double dinnerRate);
    bool loadMessRates(const std::string& owner, double& lunchRate, double& dinnerRate);
    void saveAttendance(const std::string& owner, const Attendance& a);
    std::vector<Attendance> loadAttendance(const std::string& owner);

    // ---- settings ----
    void saveAllowance(const std::string& owner, double amount);
    bool loadAllowance(const std::string& owner, double& amount);

    // ---- group ledger: shared bills, payments between members, "which member am I" ----
    void insertGroupExpense(const std::string& owner, const SharedExpense& e);
    bool deleteGroupExpense(const std::string& owner, int id);
    std::vector<SharedExpense> loadGroupExpenses(const std::string& owner);
    void insertSettlement(const std::string& owner, const Settlement& s);
    bool deleteSettlement(const std::string& owner, int id);
    std::vector<Settlement> loadSettlements(const std::string& owner);
    void saveGroupMe(const std::string& owner, const std::string& groupName, const std::string& member);
    std::map<std::string, std::string> loadGroupMe(const std::string& owner);

    // ---- groups ----
    void insertGroup(const std::string& owner, const std::string& groupName);
    void insertGroupMember(const std::string& owner, const std::string& groupName,
                           const std::string& memberName);
    std::vector<Group> loadGroups(const std::string& owner);
};

#endif
