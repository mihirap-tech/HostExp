#ifndef SECRETSTORE_H
#define SECRETSTORE_H

#include <string>

// Saves one secret (the Gemini key) in a file.
// Windows: the file is encrypted with Windows DPAPI, so it can only be decrypted by the same
// Windows user on the same computer - copying the file elsewhere reveals nothing.
// Other systems: stored as plain hex (testing only).
class SecretStore {
public:
    static void save(const std::string& path, const std::string& secret);   // throws on failure
    static std::string load(const std::string& path);                        // "" if missing or unreadable
};

#endif
