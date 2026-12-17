#include "managers/RecoveryManager.h"
#include "utils/Sha256.h"
#include <algorithm>
#include <cctype>
#include <ctime>
#include <random>
#include <stdexcept>

namespace {

const int MAX_FAILS = 5;
const long long LOCK_SECONDS = 600;

std::string newSalt() {
    static std::mt19937_64 gen{std::random_device{}()};
    static const char hex[] = "0123456789abcdef";
    std::string s;
    for (int i = 0; i < 16; ++i) s += hex[gen() % 16];
    return s;
}

}  // namespace

RecoveryManager::RecoveryManager(DatabaseManager& db) : db(db) {}

// "  Mumbai  " and "mumbai" count as the same answer.
std::string RecoveryManager::normalize(const std::string& answer) {
    std::string out;
    bool space = false;
    for (char c : answer) {
        if (std::isspace(static_cast<unsigned char>(c))) {
            space = !out.empty();
            continue;
        }
        if (space) out += ' ';
        space = false;
        out += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

const std::vector<std::string>& RecoveryManager::questions() {
    static const std::vector<std::string> list = {
        "What was your childhood nickname?",
        "What was the name of your first pet?",
        "In which city were you born?",
        "What is your favourite teacher's name?",
        "What was the name of your first school?",
        "What is your best friend's first name?"};
    return list;
}

void RecoveryManager::validate(const std::string& question, const std::string& answer) {
    if (std::find(questions().begin(), questions().end(), question) == questions().end()) {
        throw std::invalid_argument("Choose a security question so you can reset your password later.");
    }
    const std::string a = normalize(answer);
    if (a.size() < 2 || a.size() > 100) {
        throw std::invalid_argument("Your security answer must be 2 to 100 characters.");
    }
}

void RecoveryManager::setRecovery(const std::string& username, const std::string& question,
                                  const std::string& answer) {
    validate(question, answer);
    const std::string salt = newSalt();
    db.saveRecovery(username, question, salt, Sha256::hash(salt + normalize(answer)));
    attempts.erase(username);
}

bool RecoveryManager::hasRecovery(const std::string& username) {
    std::string q, s, h;
    return db.loadRecovery(username, q, s, h);
}

std::string RecoveryManager::getQuestion(const std::string& username) {
    std::string q, s, h;
    if (!db.loadRecovery(username, q, s, h)) {
        throw std::invalid_argument(
            "No security question is set for that username. Ask the app owner to reset your password.");
    }
    return q;
}

void RecoveryManager::verifyAnswer(const std::string& username, const std::string& answer) {
    const long long now = static_cast<long long>(std::time(nullptr));
    Attempts& a = attempts[username];
    if (a.lockedUntil > now) {
        const long long minutes = (a.lockedUntil - now + 59) / 60;
        throw std::invalid_argument("Too many wrong answers. Try again in " + std::to_string(minutes) + " minute(s).");
    }

    std::string question, salt, stored;
    if (!db.loadRecovery(username, question, salt, stored)) {
        throw std::invalid_argument("Wrong username or answer.");
    }
    if (Sha256::hash(salt + normalize(answer)) == stored) {
        attempts.erase(username);
        return;
    }
    if (++a.fails >= MAX_FAILS) {
        a.fails = 0;
        a.lockedUntil = now + LOCK_SECONDS;
        throw std::invalid_argument("Too many wrong answers. Try again in 10 minutes.");
    }
    throw std::invalid_argument("Wrong username or answer.");
}
