#include "server/SecretStore.h"
#include <fstream>
#include <stdexcept>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wincrypt.h>
#endif

namespace {

std::string toHex(const std::string& bytes) {
    static const char* d = "0123456789abcdef";
    std::string out;
    for (unsigned char c : bytes) {
        out += d[c >> 4];
        out += d[c & 15];
    }
    return out;
}

std::string fromHex(const std::string& hex) {
    std::string out;
    for (std::size_t i = 0; i + 1 < hex.size(); i += 2) {
        out += static_cast<char>(std::stoi(hex.substr(i, 2), nullptr, 16));
    }
    return out;
}

}  // namespace

void SecretStore::save(const std::string& path, const std::string& secret) {
    std::string stored = secret;
#ifdef _WIN32
    DATA_BLOB in;
    in.cbData = static_cast<DWORD>(secret.size());
    in.pbData = reinterpret_cast<BYTE*>(const_cast<char*>(secret.data()));
    DATA_BLOB out = {0, nullptr};
    if (!CryptProtectData(&in, L"HostExp", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) {
        throw std::runtime_error("Windows could not protect the key.");
    }
    stored.assign(reinterpret_cast<char*>(out.pbData), out.cbData);
    LocalFree(out.pbData);
#endif
    std::ofstream file(path, std::ios::trunc);
    if (!file) throw std::runtime_error("Could not save the key. Make sure the 'data' folder exists.");
    file << toHex(stored) << "\n";
}

std::string SecretStore::load(const std::string& path) {
    std::ifstream file(path);
    std::string hex;
    if (!file || !std::getline(file, hex) || hex.empty()) return "";
    try {
        std::string stored = fromHex(hex);
#ifdef _WIN32
        DATA_BLOB in;
        in.cbData = static_cast<DWORD>(stored.size());
        in.pbData = reinterpret_cast<BYTE*>(const_cast<char*>(stored.data()));
        DATA_BLOB out = {0, nullptr};
        if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) {
            return "";   // wrong Windows user or computer
        }
        std::string secret(reinterpret_cast<char*>(out.pbData), out.cbData);
        LocalFree(out.pbData);
        return secret;
#else
        return stored;
#endif
    } catch (const std::exception&) {
        return "";
    }
}
