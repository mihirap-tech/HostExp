#ifndef GROUPMANAGER_H
#define GROUPMANAGER_H

#include <map>
#include <string>
#include <vector>
#include "models/Group.h"
#include "strategies/SplitStrategy.h"

class DatabaseManager;   // forward declaration

class GroupManager {
private:
    std::map<std::string, Group> groups;
    DatabaseManager* db;     // nullptr = memory-only mode
    std::string owner;       // username that owns these groups

public:
    explicit GroupManager(DatabaseManager* db = nullptr, const std::string& owner = "");

    void createGroup(const std::string& groupName);   // throws on duplicate / empty
    void addMember(const std::string& groupName, const std::string& memberName);

    bool hasGroup(const std::string& groupName) const;
    const Group& getGroup(const std::string& groupName) const;   // throws if missing
    std::vector<std::string> groupNames() const;

    // POLYMORPHISM in action: works with ANY SplitStrategy (equal, custom, future ones).
    std::map<std::string, double> splitExpense(const std::string& groupName, double total,
                                               const SplitStrategy& strategy) const;
};

#endif
