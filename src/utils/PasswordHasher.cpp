#include "utils/PasswordHasher.h"
#include "utils/Sha256.h"
#include <cctype>
#include <chrono>
#include <cstdint>
#include <random>

namespace PasswordHasher {

namespace {

const int kIterations = 20000;

std::string toHex(const std::string& raw) {
    static const char hex[] = "0123456789abcdef";
    std::string out;
    for (unsigned char c : raw) {
        out.push_back(hex[c >> 4]);
        out.push_back(hex[c & 15]);
    }
    return out;
}

std::string randomSaltHex() {
    std::random_device rd;
    std::mt19937_64 gen(static_cast<uint64_t>(rd()) ^
                        static_cast<uint64_t>(std::chrono::high_resolution_clock::now().time_since_epoch().count()));
    std::string raw;
    for (int i = 0; i < 16; ++i) raw.push_back(static_cast<char>(gen() & 0xff));
    return toHex(raw);
}

// Salted and repeated, so guessing passwords from a stolen database is slow.
std::string stretch(const std::string& plain, const std::string& saltHex, int iterations) {
    std::string d = Sha256::hash(saltHex + plain);
    for (int i = 1; i < iterations; ++i) d = Sha256::hash(d + saltHex + plain);
    return d;
}

bool isHex(const std::string& s, std::size_t length) {
    if (s.size() != length) return false;
    for (char c : s) {
        if (!std::isxdigit(static_cast<unsigned char>(c))) return false;
    }
    return true;
}

// Splits "sha256i$N$salt$digest"; false if it is not in that shape.
bool parse(const std::string& stored, int& iterations, std::string& salt, std::string& digest) {
    const std::string prefix = "sha256i$";
    if (stored.compare(0, prefix.size(), prefix) != 0) return false;
    const std::size_t p1 = stored.find('$', prefix.size());
    if (p1 == std::string::npos) return false;
    const std::size_t p2 = stored.find('$', p1 + 1);
    if (p2 == std::string::npos) return false;
    const std::string iter = stored.substr(prefix.size(), p1 - prefix.size());
    if (iter.empty() || iter.size() > 7) return false;
    for (char c : iter) {
        if (!std::isdigit(static_cast<unsigned char>(c))) return false;
    }
    salt = stored.substr(p1 + 1, p2 - p1 - 1);
    digest = stored.substr(p2 + 1);
    iterations = std::stoi(iter);
    return iterations > 0 && isHex(salt, 32) && isHex(digest, 64);
}

}  // namespace

bool isHash(const std::string& stored) {
    int it;
    std::string salt, digest;
    return parse(stored, it, salt, digest);
}

std::string hash(const std::string& plain) {
    const std::string salt = randomSaltHex();
    return "sha256i$" + std::to_string(kIterations) + "$" + salt + "$" + stretch(plain, salt, kIterations);
}

bool verify(const std::string& plain, const std::string& stored) {
    int iterations;
    std::string salt, digest;
    if (!parse(stored, iterations, salt, digest)) return false;
    const std::string candidate = stretch(plain, salt, iterations);
    unsigned char diff = 0;                       // compare without stopping at the first difference
    for (std::size_t i = 0; i < candidate.size(); ++i) {
        diff |= static_cast<unsigned char>(candidate[i] ^ digest[i]);
    }
    return diff == 0;
}

}  // namespace PasswordHasher
