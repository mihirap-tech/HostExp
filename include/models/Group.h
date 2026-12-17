#ifndef GROUP_H
#define GROUP_H

#include <string>
#include <vector>
#include "models/Member.h"

// COMPOSITION: a Group "has" Members.
class Group {
private:
    std::string name;
    std::vector<Member> members;

public:
    explicit Group(const std::string& name);

    const std::string& getName() const;
    const std::vector<Member>& getMembers() const;
    std::size_t memberCount() const;

    bool hasMember(const std::string& memberName) const;
    void addMember(const std::string& memberName);   // throws on duplicate
};

#endif
