#ifndef CATEGORY_H
#define CATEGORY_H

#include <string>
#include <vector>

class Category {
private:
    std::string name;

public:
    Category();                          // default constructor
    explicit Category(const std::string& name);

    std::string getName() const;
    void setName(const std::string& newName);
    std::string toString() const;

    bool operator==(const Category& other) const;

    // The fixed list of categories offered when adding an expense.
    static const std::vector<std::string>& predefined();

    // Finds the predefined category matching the text (ignores upper/lower case).
    // Returns the official spelling, or "" if there is no match.
    static std::string canonicalName(const std::string& input);
};

#endif
