#include "models/Member.h"
#include <stdexcept>

Member::Member(const std::string& name) : name(name) {
    if (name.empty()) throw std::invalid_argument("Member name cannot be empty.");
}

const std::string& Member::getName() const { return name; }

bool Member::operator==(const Member& other) const {
    return name == other.name;
}
