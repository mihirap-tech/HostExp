#include "models/User.h"
#include "utils/PasswordHasher.h"
#include <stdexcept>

User::User(const std::string& name, const std::string& username,
           const std::string& password)
    : name(name), username(username) {
    if (name.empty()) throw std::invalid_argument("Name cannot be empty.");
    if (username.empty()) throw std::invalid_argument("Username cannot be empty.");
    if (PasswordHasher::isHash(password)) {
        passwordHash = password;                       // loaded from the database
    } else {
        validatePassword(password);                    // a brand-new or old plain-text password
        passwordHash = PasswordHasher::hash(password);
    }
}

void User::validatePassword(const std::string& password) {
    if (password.size() < 4) {
        throw std::invalid_argument("Password must be at least 4 characters.");
    }
}

void User::setPassword(const std::string& newPassword) {
    validatePassword(newPassword);
    passwordHash = PasswordHasher::hash(newPassword);
}

const std::string& User::getName() const { return name; }
const std::string& User::getUsername() const { return username; }
const std::string& User::getPasswordHash() const { return passwordHash; }

bool User::checkPassword(const std::string& attempt) const {
    return PasswordHasher::verify(attempt, passwordHash);
}
