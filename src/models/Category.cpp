#include "models/Category.h"
#include <cctype>
#include <stdexcept>

Category::Category() : name("Uncategorized") {}

Category::Category(const std::string& name) {
    setName(name);   // reuse validation
}

std::string Category::getName() const {
    return name;
}

void Category::setName(const std::string& newName) {
    if (newName.empty()) {
        throw std::invalid_argument("Category name cannot be empty.");
    }
    name = newName;
}

std::string Category::toString() const {
    return name;
}

bool Category::operator==(const Category& other) const {
    return name == other.name;
}

const std::vector<std::string>& Category::predefined() {
    static const std::vector<std::string> list = {
        "Food",
        "Stationery",
        "Laundry",
        "Hostel/Shared Purchases",
        "Miscellaneous"
    };
    return list;
}

std::string Category::canonicalName(const std::string& input) {
    auto lower = [](std::string s) {
        for (char& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        return s;
    };
    const std::string wanted = lower(input);
    for (const std::string& name : predefined()) {
        if (lower(name) == wanted) return name;
    }
    return "";
}
