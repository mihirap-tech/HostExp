#ifndef PASSWORDHASHER_H
#define PASSWORDHASHER_H

#include <string>

// Salted, iterated SHA-256 for passwords. They are never stored as plain text.
// Stored format:  sha256i$<iterations>$<salt hex>$<digest hex>
namespace PasswordHasher {

bool isHash(const std::string& stored);                    // does the text look like our hash format?
std::string hash(const std::string& plain);                // new random salt every time
bool verify(const std::string& plain, const std::string& stored);

}  // namespace PasswordHasher

#endif
