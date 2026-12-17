#include "managers/GroupManager.h"
#include "managers/DatabaseManager.h"
#include <stdexcept>

GroupManager::GroupManager(DatabaseManager* db, const std::string& owner)
    : db(db), owner(owner) {
    if (db) {
        for (const Group& g : db->loadGroups(owner)) {
            groups.emplace(g.getName(), g);
        }
    }
}

void GroupManager::createGroup(const std::string& groupName) {
    Group g(groupName);   // validates the name
    if (hasGroup(groupName)) {
        throw std::invalid_argument("Group already exists: " + groupName);
    }
    if (db) db->insertGroup(owner, groupName);
    groups.emplace(groupName, g);
}

void GroupManager::addMember(const std::string& groupName, const std::string& memberName) {
    auto it = groups.find(groupName);
    if (it == groups.end()) {
        throw std::invalid_argument("Group not found: " + groupName);
    }
    Group& g = it->second;
    Member validated(memberName);   // throws if the name is empty
    if (g.hasMember(memberName)) {
        throw std::invalid_argument("Member already in group: " + memberName);
    }
    if (db) db->insertGroupMember(owner, groupName, memberName);
    g.addMember(memberName);
}

bool GroupManager::hasGroup(const std::string& groupName) const {
    return groups.find(groupName) != groups.end();
}

const Group& GroupManager::getGroup(const std::string& groupName) const {
    auto it = groups.find(groupName);
    if (it == groups.end()) {
        throw std::invalid_argument("Group not found: " + groupName);
    }
    return it->second;
}

std::vector<std::string> GroupManager::groupNames() const {
    std::vector<std::string> names;
    for (const auto& pair : groups) names.push_back(pair.first);
    return names;
}

std::map<std::string, double> GroupManager::splitExpense(
    const std::string& groupName, double total, const SplitStrategy& strategy) const {
    const Group& g = getGroup(groupName);
    return strategy.split(total, g.getMembers());
}
