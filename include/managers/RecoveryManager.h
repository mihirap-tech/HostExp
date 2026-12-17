#ifndef RECOVERYMANAGER_H
#define RECOVERYMANAGER_H

#include <map>
#include <string>
#include <vector>
#include "managers/DatabaseManager.h"

// "Forgot password" support: each student picks a security question and answer.
// The answer is stored only as a salted SHA-256 hash. Wrong answers are limited
// (5 tries, then a 10 minute lock) so the answer cannot be guessed by repeating.
class RecoveryManager {
private:
    struct Attempts {
        int fails = 0;
        long long lockedUntil = 0;
    };
    DatabaseManager& db;
    std::map<std::string, Attempts> attempts;

    static std::string normalize(const std::string& answer);

public:
    explicit RecoveryManager(DatabaseManager& db);

    // The questions a student can choose from.
    static const std::vector<std::string>& questions();

    // Throws std::invalid_argument if the question or answer is not acceptable.
    static void validate(const std::string& question, const std::string& answer);

    void setRecovery(const std::string& username, const std::string& question, const std::string& answer);
    bool hasRecovery(const std::string& username);
    std::string getQuestion(const std::string& username);               // throws if none is set
    void verifyAnswer(const std::string& username, const std::string& answer);   // throws if wrong / locked
};

#endif
