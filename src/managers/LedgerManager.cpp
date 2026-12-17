#include "managers/LedgerManager.h"
#include "managers/DatabaseManager.h"
#include "utils/DateUtils.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace {
long long toPaise(double rupees) { return std::llround(rupees * 100.0); }
}

LedgerManager::LedgerManager(DatabaseManager* db, const std::string& owner, const GroupManager& groups)
    : db(db), owner(owner), groups(groups), nextExpenseId(1), nextSettlementId(1) {
    if (db) {
        expenses = db->loadGroupExpenses(owner);
        settlements = db->loadSettlements(owner);
        me = db->loadGroupMe(owner);
    }
    for (const SharedExpense& e : expenses) nextExpenseId = std::max(nextExpenseId, e.id + 1);
    for (const Settlement& s : settlements) nextSettlementId = std::max(nextSettlementId, s.id + 1);
}

int LedgerManager::addSharedExpense(const std::string& group, const std::string& payer, double total,
                                    const std::string& description, const std::string& date,
                                    const std::map<std::string, double>& shares) {
    const Group& g = groups.getGroup(group);   // throws if the group does not exist
    if (!g.hasMember(payer)) throw std::invalid_argument("The payer must be a member of the group.");
    if (!std::isfinite(total) || total <= 0) throw std::invalid_argument("Total must be greater than 0.");
    if (!DateUtils::isValid(date)) throw std::invalid_argument("Invalid date (use YYYY-MM-DD): " + date);
    if (description.size() > 100) throw std::invalid_argument("Description is too long (max 100 characters).");
    if (shares.empty()) throw std::invalid_argument("There are no shares to save.");

    long long sum = 0;
    for (const auto& s : shares) {
        if (!g.hasMember(s.first)) throw std::invalid_argument("Not a member of the group: " + s.first);
        if (s.second < 0) throw std::invalid_argument("A share cannot be negative.");
        sum += toPaise(s.second);
    }
    if (std::llabs(sum - toPaise(total)) > 1) {
        throw std::invalid_argument("The shares do not add up to the total.");
    }

    SharedExpense e;
    e.id = nextExpenseId;
    e.group = group;
    e.payer = payer;
    e.total = total;
    e.description = description;
    e.date = date;
    e.shares = shares;
    if (db) db->insertGroupExpense(owner, e);   // save first; if it fails nothing changes in memory
    expenses.push_back(e);
    return nextExpenseId++;
}

bool LedgerManager::deleteSharedExpense(int id) {
    auto it = std::find_if(expenses.begin(), expenses.end(), [id](const SharedExpense& e) { return e.id == id; });
    if (it == expenses.end()) return false;
    if (db) db->deleteGroupExpense(owner, id);
    expenses.erase(it);
    return true;
}

int LedgerManager::addSettlement(const std::string& group, const std::string& from, const std::string& to,
                                 double amount, const std::string& date) {
    const Group& g = groups.getGroup(group);
    if (!g.hasMember(from) || !g.hasMember(to)) throw std::invalid_argument("Both people must be members of the group.");
    if (from == to) throw std::invalid_argument("Someone cannot pay themselves.");
    if (!std::isfinite(amount) || amount <= 0) throw std::invalid_argument("Amount must be greater than 0.");
    if (!DateUtils::isValid(date)) throw std::invalid_argument("Invalid date (use YYYY-MM-DD): " + date);

    Settlement s;
    s.id = nextSettlementId;
    s.group = group;
    s.from = from;
    s.to = to;
    s.amount = amount;
    s.date = date;
    if (db) db->insertSettlement(owner, s);
    settlements.push_back(s);
    return nextSettlementId++;
}

bool LedgerManager::deleteSettlement(int id) {
    auto it = std::find_if(settlements.begin(), settlements.end(), [id](const Settlement& s) { return s.id == id; });
    if (it == settlements.end()) return false;
    if (db) db->deleteSettlement(owner, id);
    settlements.erase(it);
    return true;
}

void LedgerManager::setMe(const std::string& group, const std::string& member) {
    if (!groups.getGroup(group).hasMember(member)) throw std::invalid_argument("That person is not in the group.");
    if (db) db->saveGroupMe(owner, group, member);
    me[group] = member;
}

std::string LedgerManager::getMe(const std::string& group) const {
    auto it = me.find(group);
    return it == me.end() ? "" : it->second;
}

std::vector<SharedExpense> LedgerManager::expensesOf(const std::string& group) const {
    std::vector<SharedExpense> out;
    for (const SharedExpense& e : expenses) if (e.group == group) out.push_back(e);
    return out;
}

std::vector<Settlement> LedgerManager::settlementsOf(const std::string& group) const {
    std::vector<Settlement> out;
    for (const Settlement& s : settlements) if (s.group == group) out.push_back(s);
    return out;
}

std::map<std::string, double> LedgerManager::netBalances(const std::string& group) const {
    std::map<std::string, long long> paise;
    for (const Member& m : groups.getGroup(group).getMembers()) paise[m.getName()] = 0;
    for (const SharedExpense& e : expenses) {
        if (e.group != group) continue;
        paise[e.payer] += toPaise(e.total);
        for (const auto& s : e.shares) paise[s.first] -= toPaise(s.second);
    }
    for (const Settlement& s : settlements) {
        if (s.group != group) continue;
        paise[s.from] += toPaise(s.amount);
        paise[s.to] -= toPaise(s.amount);
    }
    std::map<std::string, double> net;
    for (const auto& p : paise) net[p.first] = static_cast<double>(p.second) / 100.0;
    return net;
}

std::vector<Transfer> LedgerManager::simplify(const std::string& group) const {
    std::vector<std::pair<std::string, long long>> creditors, debtors;   // debtors hold positive "owed" amounts
    for (const auto& n : netBalances(group)) {
        const long long p = toPaise(n.second);
        if (p > 0) creditors.push_back({n.first, p});
        else if (p < 0) debtors.push_back({n.first, -p});
    }
    auto bigger = [](const std::pair<std::string, long long>& a, const std::pair<std::string, long long>& b) {
        return a.second != b.second ? a.second > b.second : a.first < b.first;
    };
    std::vector<Transfer> out;
    while (!creditors.empty() && !debtors.empty()) {
        std::sort(creditors.begin(), creditors.end(), bigger);
        std::sort(debtors.begin(), debtors.end(), bigger);
        const long long pay = std::min(creditors[0].second, debtors[0].second);
        out.push_back(Transfer{debtors[0].first, creditors[0].first, static_cast<double>(pay) / 100.0});
        creditors[0].second -= pay;
        debtors[0].second -= pay;
        if (creditors[0].second == 0) creditors.erase(creditors.begin());
        if (debtors[0].second == 0) debtors.erase(debtors.begin());
    }
    return out;
}
