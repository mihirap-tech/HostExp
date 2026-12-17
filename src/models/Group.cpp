#include "models/Group.h"
#include <stdexcept>

Group::Group(const std::string& name) : name(name) {
    if (name.empty()) throw std::invalid_argument("Group name cannot be empty.");
}

const std::string& Group::getName() const { return name; }
const std::vector<Member>& Group::getMembers() const { return members; }
std::size_t Group::memberCount() const { return members.size(); }

bool Group::hasMember(const std::string& memberName) const {
    for (const Member& m : members) {
        if (m.getName() == memberName) return true;
    }
    return false;
}

void Group::addMember(const std::string& memberName) {
    if (hasMember(memberName)) {
        throw std::invalid_argument("Member already in group: " + memberName);
    }
    members.push_back(Member(memberName));   // Member's constructor validates the name
}
