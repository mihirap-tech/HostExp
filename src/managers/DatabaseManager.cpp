#include "managers/DatabaseManager.h"
#include "models/User.h"
#include "utils/PasswordHasher.h"
#include <libpq-fe.h>
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <locale>
#include <map>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace {

std::string trimWhitespace(const std::string& s) {
    std::size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) ++start;
    std::size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) --end;
    return s.substr(start, end - start);
}

// Removes any embedded connection URIs or password=... fragments before surfacing errors.
std::string sanitizeError(std::string msg) {
    while (!msg.empty() && (msg.back() == '\n' || msg.back() == '\r')) {
        msg.pop_back();
    }
    for (const std::string& scheme : {std::string("postgresql://"), std::string("postgres://")}) {
        std::size_t pos = 0;
        while ((pos = msg.find(scheme, pos)) != std::string::npos) {
            std::size_t end = pos + scheme.size();
            while (end < msg.size() && !std::isspace(static_cast<unsigned char>(msg[end]))) ++end;
            msg.replace(pos, end - pos, "[redacted-db-url]");
            pos += 17;
        }
    }
    std::size_t pwPos = 0;
    while ((pwPos = msg.find("password=", pwPos)) != std::string::npos) {
        std::size_t end = pwPos + 9;
        while (end < msg.size() && !std::isspace(static_cast<unsigned char>(msg[end]))) ++end;
        msg.replace(pwPos, end - pwPos, "password=[redacted]");
        pwPos += 19;
    }
    return msg.empty() ? "unknown PostgreSQL error" : msg;
}

std::string formatDouble(double v) {
    std::ostringstream oss;
    oss.imbue(std::locale::classic());
    oss << std::setprecision(15) << v;
    return oss.str();
}

std::string formatBool(bool v) {
    return v ? "true" : "false";
}

BudgetPeriod periodFromString(const std::string& s) {
    if (s == "Daily") return BudgetPeriod::Daily;
    if (s == "Weekly") return BudgetPeriod::Weekly;
    if (s == "Monthly") return BudgetPeriod::Monthly;
    throw std::runtime_error("Unknown budget period in database: " + s);
}

// ---------------------------------------------------------------------------
// RAII wrapper around PGresult*
// ---------------------------------------------------------------------------
class PgResult {
private:
    PGresult* res;

public:
    explicit PgResult(PGresult* r) : res(r) {}
    ~PgResult() {
        if (res) PQclear(res);
    }

    PgResult(const PgResult&) = delete;
    PgResult& operator=(const PgResult&) = delete;

    PgResult(PgResult&& other) noexcept : res(other.res) { other.res = nullptr; }
    PgResult& operator=(PgResult&& other) noexcept {
        if (this != &other) {
            if (res) PQclear(res);
            res = other.res;
            other.res = nullptr;
        }
        return *this;
    }

    bool ok() const {
        if (!res) return false;
        const ExecStatusType st = PQresultStatus(res);
        return st == PGRES_COMMAND_OK || st == PGRES_TUPLES_OK;
    }

    std::string sqlState() const {
        if (!res) return "";
        const char* state = PQresultErrorField(res, PG_DIAG_SQLSTATE);
        return state ? std::string(state) : "";
    }

    int rowCount() const { return res ? PQntuples(res) : 0; }

    int affectedRows() const {
        if (!res) return 0;
        const char* t = PQcmdTuples(res);
        if (!t || !*t) return 0;
        return std::atoi(t);
    }

    std::string text(int row, int col) const {
        if (!res || PQgetisnull(res, row, col)) return "";
        const char* v = PQgetvalue(res, row, col);
        return v ? std::string(v) : "";
    }

    int integer(int row, int col) const {
        return std::stoi(text(row, col));
    }

    double real(int row, int col) const {
        return std::stod(text(row, col));
    }

    bool boolean(int row, int col) const {
        const std::string v = text(row, col);
        return v == "t" || v == "true" || v == "1" || v == "T" || v == "TRUE";
    }
};

std::string withConnectionDefaults(const std::string& connInfo) {
    const bool isUri = connInfo.rfind("postgresql://", 0) == 0 ||
                       connInfo.rfind("postgres://", 0) == 0;
    struct DefaultParam {
        const char* prefix;
        const char* value;
    };
    static const DefaultParam kDefaults[] = {
        {"connect_timeout=", "10"},
        {"keepalives=", "1"},
        {"keepalives_idle=", "60"},
        {"keepalives_interval=", "10"},
        {"keepalives_count=", "3"}
    };
    std::string out = connInfo;
    for (const DefaultParam& param : kDefaults) {
        if (out.find(param.prefix) != std::string::npos) continue;
        if (isUri) {
            if (out.find('?') == std::string::npos) out += '?';
            else if (out.back() != '?' && out.back() != '&') out += '&';
        } else if (!out.empty() && !std::isspace(static_cast<unsigned char>(out.back()))) {
            out += ' ';
        }
        out += param.prefix;
        out += param.value;
    }
    return out;
}

PGconn* openPgConnection(const std::string& connInfo) {
    PGconn* conn = PQconnectdb(connInfo.c_str());
    if (!conn) {
        throw std::runtime_error("Database connection error: out of memory");
    }
    if (PQstatus(conn) != CONNECTION_OK) {
        const std::string err = sanitizeError(PQerrorMessage(conn));
        PQfinish(conn);
        throw std::runtime_error("Database connection error: " + err);
    }
    return conn;
}

// ---------------------------------------------------------------------------
// RAII connection lease from DatabaseManager's thread-safe pool
// ---------------------------------------------------------------------------
class PgConnLease {
private:
    const std::string& connInfo;
    std::mutex& poolMutex;
    std::vector<pg_conn*>& idlePool;
    std::size_t maxPoolSize;
    PGconn* conn;
    bool discarded;

public:
    PgConnLease(const std::string& connInfo, std::mutex& poolMutex,
                std::vector<pg_conn*>& idlePool, std::size_t maxPoolSize)
        : connInfo(connInfo), poolMutex(poolMutex), idlePool(idlePool),
          maxPoolSize(maxPoolSize), conn(nullptr), discarded(false) {
        {
            std::lock_guard<std::mutex> lock(poolMutex);
            if (!idlePool.empty()) {
                conn = idlePool.back();
                idlePool.pop_back();
            }
        }
        if (conn) {
            if (PQstatus(conn) != CONNECTION_OK) {
                PQreset(conn);
                if (PQstatus(conn) != CONNECTION_OK) {
                    PQfinish(conn);
                    conn = nullptr;
                }
            }
        }
        if (!conn) {
            conn = openPgConnection(connInfo);
        }
    }

    ~PgConnLease() {
        if (!conn) return;
        if (!discarded && PQstatus(conn) == CONNECTION_OK &&
            PQtransactionStatus(conn) == PQTRANS_IDLE) {
            std::lock_guard<std::mutex> lock(poolMutex);
            if (idlePool.size() < maxPoolSize) {
                idlePool.push_back(conn);
                return;
            }
        }
        PQfinish(conn);
    }

    PgConnLease(const PgConnLease&) = delete;
    PgConnLease& operator=(const PgConnLease&) = delete;

    PGconn* get() const { return conn; }

    void discard() { discarded = true; }

    void reconnect() {
        if (conn) {
            PQfinish(conn);
            conn = nullptr;
        }
        conn = openPgConnection(connInfo);
        discarded = false;
    }
};

bool isConnectionFailure(PGconn* conn, const PgResult& res) {
    if (!conn || PQstatus(conn) != CONNECTION_OK) return true;
    const std::string state = res.sqlState();
    // Class 08 = SQL Connection Exception (e.g. 08000, 08003, 08006).
    if (state.size() >= 2 && state[0] == '0' && state[1] == '8') return true;
    // 57P01/57P02/57P03 = admin/crash shutdown or server starting up (e.g. pooler idle close).
    return state == "57P01" || state == "57P02" || state == "57P03";
}

PgResult execParams(PgConnLease& lease, const char* sql,
                    const std::vector<std::string>& params = {},
                    bool inTransaction = false) {
    std::vector<const char*> values;
    values.reserve(params.size());
    for (const std::string& p : params) values.push_back(p.c_str());

    PgResult res(PQexecParams(
        lease.get(),
        sql,
        static_cast<int>(values.size()),
        nullptr,
        values.empty() ? nullptr : values.data(),
        nullptr,
        nullptr,
        0));

    if (!res.ok() && !inTransaction && isConnectionFailure(lease.get(), res)) {
        // Reconnect once if an idle pooled connection was closed by the server/pooler.
        lease.reconnect();
        res = PgResult(PQexecParams(
            lease.get(),
            sql,
            static_cast<int>(values.size()),
            nullptr,
            values.empty() ? nullptr : values.data(),
            nullptr,
            nullptr,
            0));
    }

    if (!res.ok()) {
        if (isConnectionFailure(lease.get(), res)) {
            lease.discard();
        }
        throw std::runtime_error("Database error: " + sanitizeError(PQerrorMessage(lease.get())));
    }
    return res;
}

PgResult execSql(PgConnLease& lease, const char* sql, bool allowReconnectRetry = false) {
    PgResult res(PQexec(lease.get(), sql));
    if (!res.ok() && allowReconnectRetry && isConnectionFailure(lease.get(), res)) {
        // Only safe for idempotent session/transaction start (e.g. BEGIN) before any work runs.
        lease.reconnect();
        res = PgResult(PQexec(lease.get(), sql));
    }
    if (!res.ok()) {
        if (isConnectionFailure(lease.get(), res)) {
            lease.discard();
        }
        throw std::runtime_error("Database error: " + sanitizeError(PQerrorMessage(lease.get())));
    }
    return res;
}

// ---------------------------------------------------------------------------
// RAII transaction guard (automatically rolls back on exception)
// ---------------------------------------------------------------------------
class PgTransaction {
private:
    PgConnLease& lease;
    bool committed;

public:
    explicit PgTransaction(PgConnLease& lease) : lease(lease), committed(false) {
        execSql(lease, "BEGIN;", true);
    }

    ~PgTransaction() {
        if (!committed) {
            try {
                if (!lease.get()) {
                    lease.discard();
                    return;
                }
                PgResult r(PQexec(lease.get(), "ROLLBACK;"));
                if (!r.ok()) lease.discard();
            } catch (...) {
                lease.discard();
            }
        }
    }

    PgTransaction(const PgTransaction&) = delete;
    PgTransaction& operator=(const PgTransaction&) = delete;

    void commit() {
        execSql(lease, "COMMIT;");
        committed = true;
    }
};

std::string ensurePasswordHashed(const std::string& passwordOrHash) {
    if (PasswordHasher::isHash(passwordOrHash)) return passwordOrHash;
    User::validatePassword(passwordOrHash);
    return PasswordHasher::hash(passwordOrHash);
}

}  // namespace

// ---------------------------------------------------------------------------
// Connection setup / teardown / schema initialization
// ---------------------------------------------------------------------------
std::string DatabaseManager::connectionUrlFromEnv() {
    if (const char* envUrl = std::getenv("DATABASE_URL")) {
        std::string url = trimWhitespace(envUrl);
        if (!url.empty()) return url;
    }

    // Local development fallback: read DATABASE_URL from .env if present.
    std::ifstream envFile(".env");
    if (envFile.is_open()) {
        std::string line;
        while (std::getline(envFile, line)) {
            std::string trimmed = trimWhitespace(line);
            if (trimmed.empty() || trimmed[0] == '#') continue;
            if (trimmed.rfind("export ", 0) == 0) trimmed = trimWhitespace(trimmed.substr(7));
            const std::size_t eq = trimmed.find('=');
            if (eq == std::string::npos) continue;
            const std::string key = trimWhitespace(trimmed.substr(0, eq));
            if (key != "DATABASE_URL") continue;
            std::string val = trimWhitespace(trimmed.substr(eq + 1));
            if (val.size() >= 2 &&
                ((val.front() == '"' && val.back() == '"') ||
                 (val.front() == '\'' && val.back() == '\''))) {
                val = val.substr(1, val.size() - 2);
            }
            if (!val.empty()) return val;
        }
    }

    throw std::runtime_error(
        "DATABASE_URL is not set. Set the DATABASE_URL environment variable "
        "to your PostgreSQL connection string (or define it in a .env file).");
}

DatabaseManager::DatabaseManager(const std::string& connectionUrl)
    : connInfo(trimWhitespace(connectionUrl)) {
    if (connInfo.empty()) {
        throw std::runtime_error("Database connection string (DATABASE_URL) cannot be empty.");
    }
    connInfo = withConnectionDefaults(connInfo);
    createTables();
}

DatabaseManager::~DatabaseManager() {
    std::lock_guard<std::mutex> lock(poolMutex);
    for (pg_conn* conn : idlePool) {
        PQfinish(conn);
    }
    idlePool.clear();
}

void DatabaseManager::createTables() {
    PgConnLease lease(connInfo, poolMutex, idlePool, MAX_POOL_SIZE);
    PgTransaction tx(lease);

    // Transaction-scoped advisory lock prevents concurrent startup DDL races.
    execSql(lease, "SELECT pg_advisory_xact_lock(72491001);");

    execSql(lease,
        "CREATE TABLE IF NOT EXISTS schema_migrations ("
        "  version    INTEGER PRIMARY KEY,"
        "  name       TEXT NOT NULL,"
        "  applied_at TIMESTAMPTZ NOT NULL DEFAULT NOW()"
        ");"
    );

    PgResult check = execParams(
        lease,
        "SELECT 1 FROM schema_migrations WHERE version = $1;",
        {"1"},
        true);

    if (check.rowCount() == 0) {
        execSql(lease,
            "CREATE TABLE IF NOT EXISTS students ("
            "  username TEXT PRIMARY KEY,"
            "  name     TEXT NOT NULL,"
            "  password TEXT NOT NULL,"
            "  roll_no  TEXT NOT NULL,"
            "  room_no  TEXT NOT NULL);"

            "CREATE TABLE IF NOT EXISTS expenses ("
            "  owner       TEXT NOT NULL REFERENCES students(username),"
            "  id          INTEGER NOT NULL,"
            "  amount      NUMERIC NOT NULL CHECK (amount > 0),"
            "  category    TEXT NOT NULL,"
            "  date        TEXT NOT NULL,"
            "  description TEXT NOT NULL DEFAULT '',"
            "  PRIMARY KEY (owner, id));"

            "CREATE TABLE IF NOT EXISTS budgets ("
            "  owner        TEXT NOT NULL REFERENCES students(username),"
            "  period       TEXT NOT NULL,"
            "  limit_amount NUMERIC NOT NULL CHECK (limit_amount > 0),"
            "  PRIMARY KEY (owner, period));"

            "CREATE TABLE IF NOT EXISTS mess_rates ("
            "  owner       TEXT PRIMARY KEY REFERENCES students(username),"
            "  lunch_rate  NUMERIC NOT NULL,"
            "  dinner_rate NUMERIC NOT NULL);"

            "CREATE TABLE IF NOT EXISTS attendance ("
            "  owner  TEXT NOT NULL REFERENCES students(username),"
            "  date   TEXT NOT NULL,"
            "  lunch  BOOLEAN NOT NULL,"
            "  dinner BOOLEAN NOT NULL,"
            "  PRIMARY KEY (owner, date));"

            "CREATE TABLE IF NOT EXISTS expense_groups ("
            "  owner TEXT NOT NULL REFERENCES students(username),"
            "  name  TEXT NOT NULL,"
            "  PRIMARY KEY (owner, name));"

            "CREATE TABLE IF NOT EXISTS group_members ("
            "  owner       TEXT NOT NULL,"
            "  group_name  TEXT NOT NULL,"
            "  member_name TEXT NOT NULL,"
            "  PRIMARY KEY (owner, group_name, member_name),"
            "  FOREIGN KEY (owner, group_name) REFERENCES expense_groups(owner, name));"

            "CREATE TABLE IF NOT EXISTS group_expenses ("
            "  owner       TEXT NOT NULL REFERENCES students(username),"
            "  id          INTEGER NOT NULL,"
            "  group_name  TEXT NOT NULL,"
            "  payer       TEXT NOT NULL,"
            "  total       NUMERIC NOT NULL CHECK (total > 0),"
            "  description TEXT NOT NULL DEFAULT '',"
            "  date        TEXT NOT NULL,"
            "  PRIMARY KEY (owner, id),"
            "  FOREIGN KEY (owner, group_name) REFERENCES expense_groups(owner, name));"

            "CREATE TABLE IF NOT EXISTS group_shares ("
            "  owner      TEXT NOT NULL,"
            "  expense_id INTEGER NOT NULL,"
            "  member     TEXT NOT NULL,"
            "  amount     NUMERIC NOT NULL,"
            "  PRIMARY KEY (owner, expense_id, member),"
            "  FOREIGN KEY (owner, expense_id) REFERENCES group_expenses(owner, id));"

            "CREATE TABLE IF NOT EXISTS group_settlements ("
            "  owner       TEXT NOT NULL REFERENCES students(username),"
            "  id          INTEGER NOT NULL,"
            "  group_name  TEXT NOT NULL,"
            "  from_member TEXT NOT NULL,"
            "  to_member   TEXT NOT NULL,"
            "  amount      NUMERIC NOT NULL CHECK (amount > 0),"
            "  date        TEXT NOT NULL,"
            "  PRIMARY KEY (owner, id),"
            "  FOREIGN KEY (owner, group_name) REFERENCES expense_groups(owner, name));"

            "CREATE TABLE IF NOT EXISTS group_me ("
            "  owner      TEXT NOT NULL,"
            "  group_name TEXT NOT NULL,"
            "  member     TEXT NOT NULL,"
            "  PRIMARY KEY (owner, group_name),"
            "  FOREIGN KEY (owner, group_name) REFERENCES expense_groups(owner, name));"

            "CREATE TABLE IF NOT EXISTS settings ("
            "  owner             TEXT PRIMARY KEY REFERENCES students(username),"
            "  monthly_allowance NUMERIC NOT NULL);"

            "CREATE TABLE IF NOT EXISTS recovery ("
            "  owner       TEXT PRIMARY KEY REFERENCES students(username),"
            "  question    TEXT NOT NULL,"
            "  salt        TEXT NOT NULL,"
            "  answer_hash TEXT NOT NULL);"

            "CREATE TABLE IF NOT EXISTS ai_consent ("
            "  owner   TEXT PRIMARY KEY REFERENCES students(username),"
            "  allowed BOOLEAN NOT NULL);"
        );

        execParams(
            lease,
            "INSERT INTO schema_migrations (version, name) VALUES ($1, $2) "
            "ON CONFLICT (version) DO NOTHING;",
            {"1", "initial_schema"},
            true);
    }

    tx.commit();
}

// ---------------------------------------------------------------------------
// Students
// ---------------------------------------------------------------------------
void DatabaseManager::insertStudent(const StudentRecord& s) {
    const std::string hashedPassword = ensurePasswordHashed(s.password);
    PgConnLease lease(connInfo, poolMutex, idlePool, MAX_POOL_SIZE);
    execParams(
        lease,
        "INSERT INTO students (username, name, password, roll_no, room_no) "
        "VALUES ($1, $2, $3, $4, $5);",
        {s.username, s.name, hashedPassword, s.rollNo, s.roomNo});
}

std::vector<StudentRecord> DatabaseManager::loadStudents() {
    PgConnLease lease(connInfo, poolMutex, idlePool, MAX_POOL_SIZE);
    PgResult res = execParams(
        lease,
        "SELECT username, name, password, roll_no, room_no FROM students ORDER BY username;");
    std::vector<StudentRecord> result;
    result.reserve(static_cast<std::size_t>(res.rowCount()));
    for (int i = 0; i < res.rowCount(); ++i) {
        result.push_back(StudentRecord{
            res.text(i, 1), res.text(i, 0), res.text(i, 2), res.text(i, 3), res.text(i, 4)});
    }
    return result;
}

void DatabaseManager::updatePassword(const std::string& username, const std::string& password) {
    const std::string hashedPassword = ensurePasswordHashed(password);
    PgConnLease lease(connInfo, poolMutex, idlePool, MAX_POOL_SIZE);
    PgResult res = execParams(
        lease,
        "UPDATE students SET password = $1 WHERE username = $2;",
        {hashedPassword, username});
    if (res.affectedRows() == 0) {
        throw std::runtime_error("No such student: " + username);
    }
}

// ---------------------------------------------------------------------------
// Expenses
// ---------------------------------------------------------------------------
void DatabaseManager::insertExpense(const std::string& owner, const Expense& e) {
    PgConnLease lease(connInfo, poolMutex, idlePool, MAX_POOL_SIZE);
    execParams(
        lease,
        "INSERT INTO expenses (owner, id, amount, category, date, description) "
        "VALUES ($1, $2, $3, $4, $5, $6);",
        {owner, std::to_string(e.getId()), formatDouble(e.getAmount()),
         e.getCategory().getName(), e.getDate(), e.getDescription()});
}

bool DatabaseManager::deleteExpense(const std::string& owner, int id) {
    PgConnLease lease(connInfo, poolMutex, idlePool, MAX_POOL_SIZE);
    PgResult res = execParams(
        lease,
        "DELETE FROM expenses WHERE owner = $1 AND id = $2;",
        {owner, std::to_string(id)});
    return res.affectedRows() > 0;
}

std::vector<Expense> DatabaseManager::loadExpenses(const std::string& owner) {
    PgConnLease lease(connInfo, poolMutex, idlePool, MAX_POOL_SIZE);
    PgResult res = execParams(
        lease,
        "SELECT id, amount, category, date, description FROM expenses "
        "WHERE owner = $1 ORDER BY id;",
        {owner});
    std::vector<Expense> result;
    result.reserve(static_cast<std::size_t>(res.rowCount()));
    for (int i = 0; i < res.rowCount(); ++i) {
        result.push_back(Expense(
            res.integer(i, 0), res.real(i, 1), Category(res.text(i, 2)),
            res.text(i, 3), res.text(i, 4)));
    }
    return result;
}

// ---------------------------------------------------------------------------
// Budgets
// ---------------------------------------------------------------------------
void DatabaseManager::saveBudget(const std::string& owner, const Budget& b) {
    PgConnLease lease(connInfo, poolMutex, idlePool, MAX_POOL_SIZE);
    execParams(
        lease,
        "INSERT INTO budgets (owner, period, limit_amount) VALUES ($1, $2, $3) "
        "ON CONFLICT (owner, period) DO UPDATE SET limit_amount = EXCLUDED.limit_amount;",
        {owner, periodToString(b.getPeriod()), formatDouble(b.getLimit())});
}

std::vector<Budget> DatabaseManager::loadBudgets(const std::string& owner) {
    PgConnLease lease(connInfo, poolMutex, idlePool, MAX_POOL_SIZE);
    PgResult res = execParams(
        lease,
        "SELECT period, limit_amount FROM budgets WHERE owner = $1 ORDER BY period;",
        {owner});
    std::vector<Budget> result;
    result.reserve(static_cast<std::size_t>(res.rowCount()));
    for (int i = 0; i < res.rowCount(); ++i) {
        result.push_back(Budget(periodFromString(res.text(i, 0)), res.real(i, 1)));
    }
    return result;
}

// ---------------------------------------------------------------------------
// Mess
// ---------------------------------------------------------------------------
void DatabaseManager::saveMessRates(const std::string& owner, double lunchRate, double dinnerRate) {
    PgConnLease lease(connInfo, poolMutex, idlePool, MAX_POOL_SIZE);
    execParams(
        lease,
        "INSERT INTO mess_rates (owner, lunch_rate, dinner_rate) VALUES ($1, $2, $3) "
        "ON CONFLICT (owner) DO UPDATE "
        "SET lunch_rate = EXCLUDED.lunch_rate, dinner_rate = EXCLUDED.dinner_rate;",
        {owner, formatDouble(lunchRate), formatDouble(dinnerRate)});
}

bool DatabaseManager::loadMessRates(const std::string& owner, double& lunchRate, double& dinnerRate) {
    PgConnLease lease(connInfo, poolMutex, idlePool, MAX_POOL_SIZE);
    PgResult res = execParams(
        lease,
        "SELECT lunch_rate, dinner_rate FROM mess_rates WHERE owner = $1;",
        {owner});
    if (res.rowCount() == 0) return false;
    lunchRate = res.real(0, 0);
    dinnerRate = res.real(0, 1);
    return true;
}

void DatabaseManager::saveAttendance(const std::string& owner, const Attendance& a) {
    PgConnLease lease(connInfo, poolMutex, idlePool, MAX_POOL_SIZE);
    execParams(
        lease,
        "INSERT INTO attendance (owner, date, lunch, dinner) VALUES ($1, $2, $3, $4) "
        "ON CONFLICT (owner, date) DO UPDATE "
        "SET lunch = EXCLUDED.lunch, dinner = EXCLUDED.dinner;",
        {owner, a.getDate(), formatBool(a.hadLunch()), formatBool(a.hadDinner())});
}

std::vector<Attendance> DatabaseManager::loadAttendance(const std::string& owner) {
    PgConnLease lease(connInfo, poolMutex, idlePool, MAX_POOL_SIZE);
    PgResult res = execParams(
        lease,
        "SELECT date, lunch, dinner FROM attendance WHERE owner = $1 ORDER BY date;",
        {owner});
    std::vector<Attendance> result;
    result.reserve(static_cast<std::size_t>(res.rowCount()));
    for (int i = 0; i < res.rowCount(); ++i) {
        result.push_back(Attendance(res.text(i, 0), res.boolean(i, 1), res.boolean(i, 2)));
    }
    return result;
}

// ---------------------------------------------------------------------------
// Groups and members
// ---------------------------------------------------------------------------
void DatabaseManager::insertGroup(const std::string& owner, const std::string& groupName) {
    PgConnLease lease(connInfo, poolMutex, idlePool, MAX_POOL_SIZE);
    execParams(
        lease,
        "INSERT INTO expense_groups (owner, name) VALUES ($1, $2);",
        {owner, groupName});
}

void DatabaseManager::insertGroupMember(const std::string& owner, const std::string& groupName,
                                        const std::string& memberName) {
    PgConnLease lease(connInfo, poolMutex, idlePool, MAX_POOL_SIZE);
    execParams(
        lease,
        "INSERT INTO group_members (owner, group_name, member_name) VALUES ($1, $2, $3);",
        {owner, groupName, memberName});
}

std::vector<Group> DatabaseManager::loadGroups(const std::string& owner) {
    PgConnLease lease(connInfo, poolMutex, idlePool, MAX_POOL_SIZE);
    PgResult groupsRes = execParams(
        lease,
        "SELECT name FROM expense_groups WHERE owner = $1 ORDER BY name;",
        {owner});

    std::vector<Group> result;
    result.reserve(static_cast<std::size_t>(groupsRes.rowCount()));
    std::map<std::string, std::size_t> indexByName;
    for (int i = 0; i < groupsRes.rowCount(); ++i) {
        const std::string name = groupsRes.text(i, 0);
        indexByName[name] = result.size();
        result.push_back(Group(name));
    }

    if (result.empty()) return result;

    PgResult membersRes = execParams(
        lease,
        "SELECT group_name, member_name FROM group_members "
        "WHERE owner = $1 ORDER BY group_name, member_name;",
        {owner});
    for (int i = 0; i < membersRes.rowCount(); ++i) {
        auto it = indexByName.find(membersRes.text(i, 0));
        if (it != indexByName.end()) {
            result[it->second].addMember(membersRes.text(i, 1));
        }
    }
    return result;
}

// ---------------------------------------------------------------------------
// Settings
// ---------------------------------------------------------------------------
void DatabaseManager::saveAllowance(const std::string& owner, double amount) {
    PgConnLease lease(connInfo, poolMutex, idlePool, MAX_POOL_SIZE);
    execParams(
        lease,
        "INSERT INTO settings (owner, monthly_allowance) VALUES ($1, $2) "
        "ON CONFLICT (owner) DO UPDATE SET monthly_allowance = EXCLUDED.monthly_allowance;",
        {owner, formatDouble(amount)});
}

bool DatabaseManager::loadAllowance(const std::string& owner, double& amount) {
    PgConnLease lease(connInfo, poolMutex, idlePool, MAX_POOL_SIZE);
    PgResult res = execParams(
        lease,
        "SELECT monthly_allowance FROM settings WHERE owner = $1;",
        {owner});
    if (res.rowCount() == 0) return false;
    amount = res.real(0, 0);
    return true;
}

// ---------------------------------------------------------------------------
// Recovery and AI permission
// ---------------------------------------------------------------------------
void DatabaseManager::saveRecovery(const std::string& owner, const std::string& question,
                                   const std::string& salt, const std::string& answerHash) {
    PgConnLease lease(connInfo, poolMutex, idlePool, MAX_POOL_SIZE);
    execParams(
        lease,
        "INSERT INTO recovery (owner, question, salt, answer_hash) VALUES ($1, $2, $3, $4) "
        "ON CONFLICT (owner) DO UPDATE "
        "SET question = EXCLUDED.question, salt = EXCLUDED.salt, answer_hash = EXCLUDED.answer_hash;",
        {owner, question, salt, answerHash});
}

bool DatabaseManager::loadRecovery(const std::string& owner, std::string& question,
                                   std::string& salt, std::string& answerHash) {
    PgConnLease lease(connInfo, poolMutex, idlePool, MAX_POOL_SIZE);
    PgResult res = execParams(
        lease,
        "SELECT question, salt, answer_hash FROM recovery WHERE owner = $1;",
        {owner});
    if (res.rowCount() == 0) return false;
    question = res.text(0, 0);
    salt = res.text(0, 1);
    answerHash = res.text(0, 2);
    return true;
}

void DatabaseManager::saveAiConsent(const std::string& owner, bool allowed) {
    PgConnLease lease(connInfo, poolMutex, idlePool, MAX_POOL_SIZE);
    execParams(
        lease,
        "INSERT INTO ai_consent (owner, allowed) VALUES ($1, $2) "
        "ON CONFLICT (owner) DO UPDATE SET allowed = EXCLUDED.allowed;",
        {owner, formatBool(allowed)});
}

bool DatabaseManager::loadAiConsent(const std::string& owner, bool& allowed) {
    PgConnLease lease(connInfo, poolMutex, idlePool, MAX_POOL_SIZE);
    PgResult res = execParams(
        lease,
        "SELECT allowed FROM ai_consent WHERE owner = $1;",
        {owner});
    if (res.rowCount() == 0) return false;
    allowed = res.boolean(0, 0);
    return true;
}

// ---------------------------------------------------------------------------
// Group ledger
// ---------------------------------------------------------------------------
void DatabaseManager::insertGroupExpense(const std::string& owner, const SharedExpense& e) {
    PgConnLease lease(connInfo, poolMutex, idlePool, MAX_POOL_SIZE);
    PgTransaction tx(lease);

    execParams(
        lease,
        "INSERT INTO group_expenses (owner, id, group_name, payer, total, description, date) "
        "VALUES ($1, $2, $3, $4, $5, $6, $7);",
        {owner, std::to_string(e.id), e.group, e.payer,
         formatDouble(e.total), e.description, e.date},
        true);

    for (const auto& share : e.shares) {
        execParams(
            lease,
            "INSERT INTO group_shares (owner, expense_id, member, amount) "
            "VALUES ($1, $2, $3, $4);",
            {owner, std::to_string(e.id), share.first, formatDouble(share.second)},
            true);
    }

    tx.commit();
}

bool DatabaseManager::deleteGroupExpense(const std::string& owner, int id) {
    PgConnLease lease(connInfo, poolMutex, idlePool, MAX_POOL_SIZE);
    PgTransaction tx(lease);

    const std::string idStr = std::to_string(id);
    execParams(
        lease,
        "DELETE FROM group_shares WHERE owner = $1 AND expense_id = $2;",
        {owner, idStr},
        true);

    PgResult res = execParams(
        lease,
        "DELETE FROM group_expenses WHERE owner = $1 AND id = $2;",
        {owner, idStr},
        true);

    const bool removed = res.affectedRows() > 0;
    tx.commit();
    return removed;
}

std::vector<SharedExpense> DatabaseManager::loadGroupExpenses(const std::string& owner) {
    PgConnLease lease(connInfo, poolMutex, idlePool, MAX_POOL_SIZE);
    PgResult expRes = execParams(
        lease,
        "SELECT id, group_name, payer, total, description, date FROM group_expenses "
        "WHERE owner = $1 ORDER BY id;",
        {owner});

    std::vector<SharedExpense> result;
    result.reserve(static_cast<std::size_t>(expRes.rowCount()));
    std::map<int, std::size_t> indexById;
    for (int i = 0; i < expRes.rowCount(); ++i) {
        SharedExpense e;
        e.id = expRes.integer(i, 0);
        e.group = expRes.text(i, 1);
        e.payer = expRes.text(i, 2);
        e.total = expRes.real(i, 3);
        e.description = expRes.text(i, 4);
        e.date = expRes.text(i, 5);
        indexById[e.id] = result.size();
        result.push_back(e);
    }

    if (result.empty()) return result;

    PgResult sharesRes = execParams(
        lease,
        "SELECT expense_id, member, amount FROM group_shares "
        "WHERE owner = $1 ORDER BY expense_id, member;",
        {owner});
    for (int i = 0; i < sharesRes.rowCount(); ++i) {
        auto it = indexById.find(sharesRes.integer(i, 0));
        if (it != indexById.end()) {
            result[it->second].shares[sharesRes.text(i, 1)] = sharesRes.real(i, 2);
        }
    }
    return result;
}

void DatabaseManager::insertSettlement(const std::string& owner, const Settlement& s) {
    PgConnLease lease(connInfo, poolMutex, idlePool, MAX_POOL_SIZE);
    execParams(
        lease,
        "INSERT INTO group_settlements (owner, id, group_name, from_member, to_member, amount, date) "
        "VALUES ($1, $2, $3, $4, $5, $6, $7);",
        {owner, std::to_string(s.id), s.group, s.from, s.to,
         formatDouble(s.amount), s.date});
}

bool DatabaseManager::deleteSettlement(const std::string& owner, int id) {
    PgConnLease lease(connInfo, poolMutex, idlePool, MAX_POOL_SIZE);
    PgResult res = execParams(
        lease,
        "DELETE FROM group_settlements WHERE owner = $1 AND id = $2;",
        {owner, std::to_string(id)});
    return res.affectedRows() > 0;
}

std::vector<Settlement> DatabaseManager::loadSettlements(const std::string& owner) {
    PgConnLease lease(connInfo, poolMutex, idlePool, MAX_POOL_SIZE);
    PgResult res = execParams(
        lease,
        "SELECT id, group_name, from_member, to_member, amount, date FROM group_settlements "
        "WHERE owner = $1 ORDER BY id;",
        {owner});
    std::vector<Settlement> result;
    result.reserve(static_cast<std::size_t>(res.rowCount()));
    for (int i = 0; i < res.rowCount(); ++i) {
        Settlement s;
        s.id = res.integer(i, 0);
        s.group = res.text(i, 1);
        s.from = res.text(i, 2);
        s.to = res.text(i, 3);
        s.amount = res.real(i, 4);
        s.date = res.text(i, 5);
        result.push_back(s);
    }
    return result;
}

void DatabaseManager::saveGroupMe(const std::string& owner, const std::string& groupName, const std::string& member) {
    PgConnLease lease(connInfo, poolMutex, idlePool, MAX_POOL_SIZE);
    execParams(
        lease,
        "INSERT INTO group_me (owner, group_name, member) VALUES ($1, $2, $3) "
        "ON CONFLICT (owner, group_name) DO UPDATE SET member = EXCLUDED.member;",
        {owner, groupName, member});
}

std::map<std::string, std::string> DatabaseManager::loadGroupMe(const std::string& owner) {
    PgConnLease lease(connInfo, poolMutex, idlePool, MAX_POOL_SIZE);
    PgResult res = execParams(
        lease,
        "SELECT group_name, member FROM group_me WHERE owner = $1 ORDER BY group_name;",
        {owner});
    std::map<std::string, std::string> result;
    for (int i = 0; i < res.rowCount(); ++i) {
        result[res.text(i, 0)] = res.text(i, 1);
    }
    return result;
}
