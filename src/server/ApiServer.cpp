#include "server/ApiServer.h"
#include "httplib.h"
#include "json.hpp"
#include "managers/ExportManager.h"
#include "managers/ExpenseParser.h"
#include "strategies/CustomSplit.h"
#include "strategies/EqualSplit.h"
#include "utils/DateUtils.h"
#include "utils/PasswordHasher.h"
#include <ctime>
#include <functional>
#include <iostream>
#include <iterator>
#include <random>

using json = nlohmann::json;

namespace {

// What a route returns: JSON by default, or any text (used for CSV downloads).
struct Out {
    std::string body;
    std::string type = "application/json; charset=utf-8";
    Out(const json& j) : body(j.dump()) {}
    Out(const std::string& b, const std::string& t) : body(b), type(t) {}
};

struct HttpError {
    int status;
    std::string message;
};

json bodyOf(const httplib::Request& req) {
    return req.body.empty() ? json::object() : json::parse(req.body);
}

json toJson(const Expense& e) {
    return {{"id", e.getId()}, {"amount", e.getAmount()}, {"category", e.getCategory().getName()},
            {"date", e.getDate()}, {"description", e.getDescription()}};
}

json toJson(const BudgetStatus& s) {
    return {{"period", periodToString(s.period)}, {"limit", s.limit}, {"spent", s.spent},
            {"remaining", s.remaining}, {"level", BudgetManager::levelToString(s.level)}, {"set", true}};
}

json toJson(const MonthSnapshot& s) {
    return {{"month", s.month}, {"day", s.day}, {"daysInMonth", s.daysInMonth}, {"daysLeft", s.daysLeft},
            {"spent", s.spent}, {"hasLimit", s.hasLimit}, {"limit", s.limit}, {"remaining", s.remaining},
            {"perDay", s.perDay}, {"projected", s.projected}, {"safePerDay", s.safePerDay},
            {"byCategory", s.byCategory}, {"topCategory", s.topCategory}, {"topShare", s.topShare},
            {"messBill", s.messBill}, {"allowance", s.allowance}};
}

BudgetPeriod periodFrom(const std::string& name) {
    if (name == "Daily") return BudgetPeriod::Daily;
    if (name == "Weekly") return BudgetPeriod::Weekly;
    if (name == "Monthly") return BudgetPeriod::Monthly;
    throw std::invalid_argument("Period must be Daily, Weekly or Monthly.");
}

// Brute-force guard: after too many wrong attempts the account is locked for a while.
template <class Map>
void checkLock(Map& m, const std::string& key) {
    auto it = m.find(key);
    if (it == m.end()) return;
    const long long now = static_cast<long long>(std::time(nullptr));
    if (it->second.until > now) {
        const long long mins = (it->second.until - now + 59) / 60;
        throw HttpError{429, "Too many wrong attempts. Try again in " + std::to_string(mins) + " minute(s)."};
    }
    if (it->second.until != 0) m.erase(it);   // lock expired
}

template <class Map>
void recordFail(Map& m, const std::string& key, int maxFails, int lockMinutes) {
    auto& t = m[key];
    if (++t.fails >= maxFails) {
        t.until = static_cast<long long>(std::time(nullptr)) + lockMinutes * 60LL;
        t.fails = 0;
    }
}

std::string newToken() {
    static std::mt19937_64 gen{std::random_device{}()};
    static const char hex[] = "0123456789abcdef";
    std::string t;
    for (int i = 0; i < 32; ++i) t += hex[gen() % 16];
    return t;
}

std::string monthParam(const httplib::Request& req) {
    return req.has_param("month") ? req.get_param_value("month")
                                  : DateUtils::monthOf(DateUtils::today());
}

}  // namespace

ApiServer::ApiServer(DatabaseManager& db)
    : db(db), recovery(db) {
    for (const StudentRecord& r : db.loadStudents()) {
        auto student = std::make_unique<Student>(r.name, r.username, r.password, r.rollNo, r.roomNo);
        if (!PasswordHasher::isHash(r.password)) {
            db.updatePassword(r.username, student->getPasswordHash());   // upgrade an old plain-text password
        }
        students[r.username] = std::move(student);
        store[r.username] = std::make_unique<AppData>(&db, r.username);
    }
}

std::size_t ApiServer::studentCount() const { return students.size(); }

bool ApiServer::run(const std::string& host, int port, const std::string& webRoot) {
    httplib::Server svr;

    // Wraps a route: one request at a time, login check, and uniform JSON errors.
    using Handler = std::function<Out(AppData*, const std::string&, const httplib::Request&)>;
    auto wrap = [this](bool needsLogin, Handler fn) {
        return [this, needsLogin, fn](const httplib::Request& req, httplib::Response& res) {
            std::lock_guard<std::mutex> lock(mutex);
            try {
                AppData* data = nullptr;
                std::string user;
                if (needsLogin) {
                    auto it = sessions.find(req.get_header_value("X-Token"));
                    if (it == sessions.end()) throw HttpError{401, "Please log in first."};
                    user = it->second;
                    data = store[user].get();
                }
                Out out = fn(data, user, req);
                res.set_content(out.body, out.type);
            } catch (const HttpError& e) {
                res.status = e.status;
                res.set_content(json{{"error", e.message}}.dump(), "application/json; charset=utf-8");
            } catch (const json::exception&) {
                res.status = 400;
                res.set_content(json{{"error", "Invalid or missing input."}}.dump(), "application/json; charset=utf-8");
            } catch (const std::invalid_argument& e) {
                res.status = 400;
                res.set_content(json{{"error", e.what()}}.dump(), "application/json; charset=utf-8");
            } catch (const std::exception& e) {
                std::cerr << "Server error on " << req.method << " " << req.path << ": " << e.what() << "\n";
                res.status = 500;
                res.set_content(json{{"error", "Server error. Please try again."}}.dump(), "application/json; charset=utf-8");
            }
        };
    };

    // ---------------- accounts ----------------
    svr.Post("/api/register", wrap(false, [this](AppData*, const std::string&, const httplib::Request& req) -> Out {
        json b = bodyOf(req);
        const std::string username = b.at("username");
        if (students.count(username)) throw std::invalid_argument("That username is already taken.");
        const std::string name = b.at("name"), password = b.at("password");
        const std::string roll = b.value("rollNo", ""), room = b.value("roomNo", "");
        const std::string question = b.value("question", ""), answer = b.value("answer", "");
        RecoveryManager::validate(question, answer);   // question must be from the list
        auto student = std::make_unique<Student>(name, username, password, roll, room);   // validates and hashes
        db.insertStudent(StudentRecord{name, username, student->getPasswordHash(), roll, room});
        recovery.setRecovery(username, question, answer);
        students[username] = std::move(student);
        store[username] = std::make_unique<AppData>(&db, username);
        return json{{"ok", true}};
    }));

    svr.Post("/api/login", wrap(false, [this](AppData*, const std::string&, const httplib::Request& req) -> Out {
        json b = bodyOf(req);
        const std::string username = b.at("username").get<std::string>();
        const std::string key = "login:" + username;
        checkLock(throttles, key);
        auto it = students.find(username);
        if (it == students.end() || !it->second->checkPassword(b.at("password").get<std::string>())) {
            recordFail(throttles, key, 8, 10);
            throw HttpError{401, "Wrong username or password."};
        }
        throttles.erase(key);
        const std::string token = newToken();
        sessions[token] = it->first;
        const Student& s = *it->second;
        return json{{"token", token}, {"user", {{"name", s.getName()}, {"username", s.getUsername()},
                                                 {"rollNo", s.getRollNo()}, {"roomNo", s.getRoomNo()}}}};
    }));

    // ---------------- forgot password (security question) ----------------
    svr.Get("/api/recovery/questions", wrap(false, [](AppData*, const std::string&, const httplib::Request&) -> Out {
        return json{{"questions", RecoveryManager::questions()}};
    }));

    svr.Post("/api/recover/question", wrap(false, [this](AppData*, const std::string&, const httplib::Request& req) -> Out {
        // Gives the same message whether the account does not exist or has no question yet.
        return json{{"question", recovery.getQuestion(bodyOf(req).at("username").get<std::string>())}};
    }));

    svr.Post("/api/recover/reset", wrap(false, [this](AppData*, const std::string&, const httplib::Request& req) -> Out {
        json b = bodyOf(req);
        const std::string username = b.at("username").get<std::string>();
        recovery.getQuestion(username);   // throws the same message for unknown accounts
        auto it = students.find(username);
        if (it == students.end()) throw std::invalid_argument("That account could not be found.");
        recovery.verifyAnswer(username, b.at("answer").get<std::string>());   // throws if wrong, locks after 5 misses
        it->second->setPassword(b.at("newPassword").get<std::string>());   // checks the length
        db.updatePassword(username, it->second->getPasswordHash());
        for (auto s = sessions.begin(); s != sessions.end();) {            // log the account out everywhere
            s = (s->second == username) ? sessions.erase(s) : std::next(s);
        }
        throttles.erase("login:" + username);
        return json{{"ok", true}};
    }));

    svr.Get("/api/recovery", wrap(true, [this](AppData*, const std::string& user, const httplib::Request&) -> Out {
        const bool isSet = recovery.hasRecovery(user);
        return json{{"set", isSet}, {"question", isSet ? recovery.getQuestion(user) : ""}};
    }));

    svr.Post("/api/recovery", wrap(true, [this](AppData*, const std::string& user, const httplib::Request& req) -> Out {
        json b = bodyOf(req);
        const std::string key = "pw:" + user;
        checkLock(throttles, key);
        if (!students[user]->checkPassword(b.at("currentPassword").get<std::string>())) {
            recordFail(throttles, key, 5, 10);
            throw HttpError{401, "Your current password is not correct."};
        }
        throttles.erase(key);
        recovery.setRecovery(user, b.at("question").get<std::string>(), b.at("answer").get<std::string>());
        return json{{"ok", true}};
    }));

    svr.Post("/api/logout", wrap(true, [this](AppData*, const std::string&, const httplib::Request& req) -> Out {
        sessions.erase(req.get_header_value("X-Token"));
        return json{{"ok", true}};
    }));

    svr.Get("/api/me", wrap(true, [this](AppData* d, const std::string& user, const httplib::Request&) -> Out {
        const Student& s = *students[user];
        return json{{"name", s.getName()}, {"username", s.getUsername()}, {"rollNo", s.getRollNo()},
                    {"roomNo", s.getRoomNo()}, {"allowance", d->budget.getMonthlyAllowance()},
                    {"today", DateUtils::today()}};
    }));

    svr.Post("/api/allowance", wrap(true, [](AppData* d, const std::string&, const httplib::Request& req) -> Out {
        d->budget.setMonthlyAllowance(bodyOf(req).at("amount").get<double>());
        return json{{"allowance", d->budget.getMonthlyAllowance()}};
    }));

    // ---------------- expenses ----------------
    svr.Get("/api/categories", wrap(false, [](AppData*, const std::string&, const httplib::Request&) -> Out {
        return json{{"categories", Category::predefined()}};
    }));

    svr.Get("/api/expenses", wrap(true, [](AppData* d, const std::string&, const httplib::Request& req) -> Out {
        std::vector<Expense> list = req.has_param("month") ? d->expenses.getByMonth(req.get_param_value("month"))
                                                           : d->expenses.getAll();
        json arr = json::array();
        double total = 0;
        for (auto it = list.rbegin(); it != list.rend(); ++it) {   // newest first
            arr.push_back(toJson(*it));
            total += it->getAmount();
        }
        return json{{"expenses", arr}, {"total", total}, {"count", list.size()}};
    }));

    svr.Post("/api/expenses", wrap(true, [](AppData* d, const std::string&, const httplib::Request& req) -> Out {
        json b = bodyOf(req);
        const std::string today = DateUtils::today();
        int id = d->expenses.addExpense(b.at("amount").get<double>(), b.at("category").get<std::string>(),
                                        b.value("date", today), b.value("description", ""));
        json warnings = json::array();
        for (BudgetPeriod p : {BudgetPeriod::Daily, BudgetPeriod::Weekly, BudgetPeriod::Monthly}) {
            if (!d->budget.hasBudget(p)) continue;
            BudgetStatus st = d->budget.checkStatus(p, d->expenses.getAll(), today);
            if (st.level != BudgetLevel::Safe) warnings.push_back(toJson(st));
        }
        return json{{"id", id}, {"warnings", warnings}};
    }));

    svr.Delete(R"(/api/expenses/(\d+))", wrap(true, [](AppData* d, const std::string&, const httplib::Request& req) -> Out {
        if (!d->expenses.deleteExpense(std::stoi(req.matches[1]))) throw HttpError{404, "Expense not found."};
        return json{{"ok", true}};
    }));

    svr.Post("/api/parse", wrap(true, [](AppData*, const std::string&, const httplib::Request& req) -> Out {
        ParsedExpense p = ExpenseParser::parse(bodyOf(req).at("text").get<std::string>(), DateUtils::today());
        return json{{"ok", p.ok}, {"amount", p.amount}, {"category", p.category}, {"date", p.date},
                    {"description", p.description}};
    }));

    // ---------------- budget ----------------
    svr.Get("/api/budget", wrap(true, [](AppData* d, const std::string&, const httplib::Request&) -> Out {
        const std::string today = DateUtils::today();
        json list = json::array();
        for (BudgetPeriod p : {BudgetPeriod::Daily, BudgetPeriod::Weekly, BudgetPeriod::Monthly}) {
            if (d->budget.hasBudget(p)) list.push_back(toJson(d->budget.checkStatus(p, d->expenses.getAll(), today)));
            else list.push_back({{"period", periodToString(p)}, {"set", false}});
        }
        return json{{"budgets", list}, {"snapshot", toJson(d->chatbot.snapshot(today))}};
    }));

    svr.Post("/api/budget", wrap(true, [](AppData* d, const std::string&, const httplib::Request& req) -> Out {
        json b = bodyOf(req);
        d->budget.setBudget(periodFrom(b.at("period").get<std::string>()), b.at("limit").get<double>());
        return json{{"ok", true}};
    }));

    // ---------------- mess ----------------
    svr.Get("/api/mess", wrap(true, [](AppData* d, const std::string&, const httplib::Request& req) -> Out {
        const std::string month = monthParam(req);
        MessBill bill = d->mess.calculateBill(month);
        json records = json::array();
        for (const Attendance& a : d->mess.getRecords()) {
            if (DateUtils::monthOf(a.getDate()) == month) {
                records.push_back({{"date", a.getDate()}, {"lunch", a.hadLunch()}, {"dinner", a.hadDinner()}});
            }
        }
        return json{{"month", month}, {"lunchRate", d->mess.getLunchRate()}, {"dinnerRate", d->mess.getDinnerRate()},
                    {"lunches", bill.getLunches()}, {"dinners", bill.getDinners()}, {"total", bill.total()},
                    {"records", records}};
    }));

    svr.Post("/api/mess/attendance", wrap(true, [](AppData* d, const std::string&, const httplib::Request& req) -> Out {
        json b = bodyOf(req);
        d->mess.markAttendance(b.value("date", DateUtils::today()), b.at("lunch").get<bool>(), b.at("dinner").get<bool>());
        return json{{"ok", true}};
    }));

    svr.Post("/api/mess/rates", wrap(true, [](AppData* d, const std::string&, const httplib::Request& req) -> Out {
        json b = bodyOf(req);
        d->mess.setRates(b.at("lunch").get<double>(), b.at("dinner").get<double>());
        return json{{"ok", true}};
    }));

    // ---------------- groups ----------------
    svr.Get("/api/groups", wrap(true, [](AppData* d, const std::string&, const httplib::Request&) -> Out {
        json arr = json::array();
        for (const std::string& name : d->groups.groupNames()) {
            json members = json::array();
            for (const Member& m : d->groups.getGroup(name).getMembers()) members.push_back(m.getName());
            arr.push_back({{"name", name}, {"members", members}, {"me", d->ledger.getMe(name)}});
        }
        return json{{"groups", arr}};
    }));

    svr.Post("/api/groups", wrap(true, [this](AppData* d, const std::string& user, const httplib::Request& req) -> Out {
        json b = bodyOf(req);
        const std::string name = b.at("name").get<std::string>();
        d->groups.createGroup(name);
        if (b.value("includeMe", false)) {   // add the student as the first member and remember "this is me"
            const std::string full = students[user]->getName();
            const std::string myName = full.substr(0, full.find(' '));
            d->groups.addMember(name, myName);
            d->ledger.setMe(name, myName);
        }
        return json{{"ok", true}};
    }));

    svr.Post("/api/groups/me", wrap(true, [](AppData* d, const std::string&, const httplib::Request& req) -> Out {
        json b = bodyOf(req);
        d->ledger.setMe(b.at("group").get<std::string>(), b.at("member").get<std::string>());
        return json{{"ok", true}};
    }));

    svr.Post("/api/groups/members", wrap(true, [](AppData* d, const std::string&, const httplib::Request& req) -> Out {
        json b = bodyOf(req);
        d->groups.addMember(b.at("group").get<std::string>(), b.at("member").get<std::string>());
        return json{{"ok", true}};
    }));

    svr.Post("/api/split", wrap(true, [](AppData* d, const std::string&, const httplib::Request& req) -> Out {
        json b = bodyOf(req);
        const std::string group = b.at("group").get<std::string>();
        const double total = b.at("total").get<double>();
        const std::string mode = b.value("mode", "equal");
        std::map<std::string, double> shares;
        std::string strategyName;
        if (mode == "custom") {
            CustomSplit strategy(b.at("amounts").get<std::map<std::string, double>>());
            shares = d->groups.splitExpense(group, total, strategy);
            strategyName = strategy.name();
        } else {
            EqualSplit strategy;
            shares = d->groups.splitExpense(group, total, strategy);
            strategyName = strategy.name();
        }
        return json{{"shares", shares}, {"strategy", strategyName}, {"total", total}};
    }));

    // ---------------- group ledger: who paid, who owes whom ----------------
    svr.Get("/api/ledger", wrap(true, [](AppData* d, const std::string&, const httplib::Request& req) -> Out {
        const std::string group = req.get_param_value("group");
        const Group& g = d->groups.getGroup(group);
        const std::string me = d->ledger.getMe(group);
        json members = json::array();
        for (const Member& m : g.getMembers()) members.push_back(m.getName());

        json transfers = json::array();
        double youOwe = 0, owedToYou = 0;
        for (const Transfer& t : d->ledger.simplify(group)) {
            transfers.push_back({{"from", t.from}, {"to", t.to}, {"amount", t.amount}});
            if (!me.empty() && t.from == me) youOwe += t.amount;
            if (!me.empty() && t.to == me) owedToYou += t.amount;
        }
        json expenses = json::array();
        const std::vector<SharedExpense> all = d->ledger.expensesOf(group);
        for (auto it = all.rbegin(); it != all.rend(); ++it) {   // newest first
            expenses.push_back({{"id", it->id}, {"payer", it->payer}, {"total", it->total},
                                {"description", it->description}, {"date", it->date}, {"shares", it->shares}});
        }
        json settled = json::array();
        const std::vector<Settlement> done = d->ledger.settlementsOf(group);
        for (auto it = done.rbegin(); it != done.rend(); ++it) {
            settled.push_back({{"id", it->id}, {"from", it->from}, {"to", it->to}, {"amount", it->amount}, {"date", it->date}});
        }
        return json{{"group", group}, {"members", members}, {"me", me}, {"net", d->ledger.netBalances(group)},
                    {"transfers", transfers}, {"youOwe", youOwe}, {"owedToYou", owedToYou},
                    {"expenses", expenses}, {"settlements", settled}};
    }));

    svr.Post("/api/ledger/expense", wrap(true, [](AppData* d, const std::string&, const httplib::Request& req) -> Out {
        json b = bodyOf(req);
        const std::string group = b.at("group").get<std::string>();
        const double total = b.at("total").get<double>();
        std::map<std::string, double> shares;
        if (b.value("mode", "equal") == "custom") {
            CustomSplit strategy(b.at("amounts").get<std::map<std::string, double>>());
            shares = d->groups.splitExpense(group, total, strategy);
        } else {
            EqualSplit strategy;
            shares = d->groups.splitExpense(group, total, strategy);
        }
        const int id = d->ledger.addSharedExpense(group, b.at("payer").get<std::string>(), total,
                                                  b.value("description", ""), b.value("date", DateUtils::today()), shares);
        return json{{"id", id}};
    }));

    svr.Delete(R"(/api/ledger/expense/(\d+))", wrap(true, [](AppData* d, const std::string&, const httplib::Request& req) -> Out {
        if (!d->ledger.deleteSharedExpense(std::stoi(req.matches[1]))) throw HttpError{404, "Shared expense not found."};
        return json{{"ok", true}};
    }));

    svr.Post("/api/ledger/settle", wrap(true, [](AppData* d, const std::string&, const httplib::Request& req) -> Out {
        json b = bodyOf(req);
        const int id = d->ledger.addSettlement(b.at("group").get<std::string>(), b.at("from").get<std::string>(),
                                               b.at("to").get<std::string>(), b.at("amount").get<double>(),
                                               b.value("date", DateUtils::today()));
        return json{{"id", id}};
    }));

    svr.Delete(R"(/api/ledger/settlement/(\d+))", wrap(true, [](AppData* d, const std::string&, const httplib::Request& req) -> Out {
        if (!d->ledger.deleteSettlement(std::stoi(req.matches[1]))) throw HttpError{404, "Payment not found."};
        return json{{"ok", true}};
    }));

    // ---------------- analytics and export ----------------
    svr.Get("/api/analytics", wrap(true, [](AppData* d, const std::string&, const httplib::Request& req) -> Out {
        const std::string month = monthParam(req);
        MonthlySummary s = d->analytics.monthlySummary(month);
        json daily = json::array();
        const std::string today = DateUtils::today();
        for (int i = 6; i >= 0; --i) {
            const std::string day = DateUtils::addDays(today, -i);
            double sum = 0;
            for (const Expense& e : d->expenses.getAll()) if (e.getDate() == day) sum += e.getAmount();
            daily.push_back({{"date", day}, {"total", sum}});
        }
        return json{{"month", month},
                    {"summary", {{"total", s.total}, {"count", s.count}, {"topCategory", s.topCategory},
                                 {"categoryTotals", s.categoryTotals}}},
                    {"allTime", {{"total", d->analytics.totalSpending()}, {"categoryTotals", d->analytics.categoryTotals()}}},
                    {"monthly", d->analytics.monthlyTotals()}, {"daily", daily}};
    }));

    svr.Get("/api/export/expenses", wrap(true, [](AppData* d, const std::string&, const httplib::Request&) -> Out {
        return Out(ExportManager::expensesToCsv(d->expenses.getAll()), "text/csv; charset=utf-8");
    }));

    svr.Get("/api/export/summary", wrap(true, [](AppData* d, const std::string&, const httplib::Request& req) -> Out {
        return Out(ExportManager::summaryToCsv(d->analytics.monthlySummary(monthParam(req))), "text/csv; charset=utf-8");
    }));

    // ---------------- chatbot (built-in, runs on this computer) ----------------
    svr.Post("/api/chat", wrap(true, [](AppData* d, const std::string&, const httplib::Request& req) -> Out {
        ChatReply r = d->chatbot.reply(bodyOf(req).at("message").get<std::string>(), DateUtils::today());
        return json{{"reply", r.text}, {"suggestions", r.suggestions}, {"source", "builtin"}};
    }));

    // ---------------- the web pages ----------------
    if (!svr.set_mount_point("/", webRoot)) {
        std::cout << "Warning: web folder '" << webRoot << "' not found. Run from the HostExp folder.\n";
    }

    svr.set_exception_handler([](const httplib::Request&, httplib::Response& res, std::exception_ptr) {
        res.status = 500;
        res.set_content(json{{"error", "Internal server error."}}.dump(), "application/json; charset=utf-8");
    });

    return svr.listen(host, port);
}
