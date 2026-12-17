#ifndef USER_H
#define USER_H

#include <string>

// ABSTRACT base class (has pure virtual functions, so it cannot be instantiated).
class User {
private:
    std::string name;
    std::string username;
    std::string passwordHash;   // salted hash - the real password is never kept

public:
    // "password" may be a plain password (it is validated and hashed) or an already-hashed
    // value loaded from the database.
    User(const std::string& name, const std::string& username,
         const std::string& password);
    virtual ~User() = default;   // virtual destructor: needed for safe polymorphism

    const std::string& getName() const;
    const std::string& getUsername() const;
    bool checkPassword(const std::string& attempt) const;
    const std::string& getPasswordHash() const;   // what the database stores

    // Throws std::invalid_argument if the password is not acceptable (min 4 characters).
    static void validatePassword(const std::string& password);
    void setPassword(const std::string& newPassword);   // validates, then replaces

    // Pure virtual: every kind of user must describe itself.
    // (No console output here, so any UI - console or GUI - can use these.)
    virtual std::string getRole() const = 0;
    virtual std::string describe() const = 0;   // short text for a title bar / header
};

#endif
