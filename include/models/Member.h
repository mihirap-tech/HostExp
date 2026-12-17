#ifndef MEMBER_H
#define MEMBER_H

#include <string>

// A person inside a group (e.g. a roommate).
class Member {
private:
    std::string name;

public:
    explicit Member(const std::string& name);

    const std::string& getName() const;
    bool operator==(const Member& other) const;
};

#endif
