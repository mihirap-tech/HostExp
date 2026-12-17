// HostExp - web server entry point.
//   hostexp                         start the app on http://0.0.0.0:$PORT (default 8080)
//   hostexp 8081                    start on another port
// Developer commands (run once, then exit):
//   hostexp --reset-password <username> <new password>

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include "managers/DatabaseManager.h"
#include "models/Student.h"
#include "server/ApiServer.h"

namespace {

int resolvePortFromEnv(int fallback) {
    if (const char* envPort = std::getenv("PORT")) {
        if (*envPort != '\0') {
            char* end = nullptr;
            const long parsed = std::strtol(envPort, &end, 10);
            if (end != envPort && *end == '\0' && parsed > 0 && parsed <= 65535) {
                return static_cast<int>(parsed);
            }
            throw std::runtime_error(std::string("Invalid PORT environment variable: ") + envPort);
        }
    }
    return fallback;
}

std::string resolveHostFromEnv() {
    if (const char* envHost = std::getenv("HOST")) {
        if (*envHost != '\0') return std::string(envHost);
    }
    return "0.0.0.0";
}

std::string resolveWebRoot() {
    if (std::filesystem::exists("web/index.html")) return "web";
    if (std::filesystem::exists("../web/index.html")) return "../web";
    return "web";
}

int resetPassword(const std::string& username, const std::string& newPassword) {
    DatabaseManager db(DatabaseManager::connectionUrlFromEnv());
    for (const StudentRecord& r : db.loadStudents()) {
        if (r.username != username) continue;
        Student s(r.name, r.username, r.password, r.rollNo, r.roomNo);
        s.setPassword(newPassword);   // checks the length and hashes it
        db.updatePassword(username, s.getPasswordHash());
        std::cout << "Password reset for '" << username << "'.\n";
        return 0;
    }
    std::cout << "No account named '" << username << "'.\n";
    return 1;
}

}  // namespace

int main(int argc, char** argv) {
    bool commandMode = false;   // true for --reset-password
    try {
        int port = resolvePortFromEnv(8080);

        if (argc > 1) {
            const std::string arg = argv[1];
            commandMode = arg.rfind("--", 0) == 0;
            if (arg == "--reset-password") {
                if (argc < 4) {
                    std::cout << "Usage: hostexp --reset-password <username> <new password>\n";
                    return 1;
                }
                return resetPassword(argv[2], argv[3]);
            }
            char* end = nullptr;
            const long cliPort = std::strtol(arg.c_str(), &end, 10);
            if (end == arg.c_str() || *end != '\0' || cliPort <= 0 || cliPort > 65535) {
                std::cout << "Unknown option '" << arg << "'. Give a port number, or see the top of this file.\n";
                return 1;
            }
            port = static_cast<int>(cliPort);
        }

        const std::string host = resolveHostFromEnv();
        const std::string webRoot = resolveWebRoot();
        DatabaseManager db(DatabaseManager::connectionUrlFromEnv());
        ApiServer server(db);

        std::cout << "=== HostExp - Hostel Expense Manager ===\n"
                  << server.studentCount() << " student(s) loaded from PostgreSQL\n"
                  << "Listening on http://" << host << ":" << port
                  << " (local: http://localhost:" << port << ")\n"
                  << "Press Ctrl+C to stop.\n" << std::flush;

        if (!server.run(host, port, webRoot)) {
            std::cout << "Could not start on " << host << ":" << port
                      << ". Is HostExp already running? Try another port.\n";
            return 1;
        }
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n";
        if (!commandMode) {
            std::cerr << "Check that DATABASE_URL is set to a valid PostgreSQL connection string "
                      << "and run from the HostExp project folder (containing 'web').\n";
        }
        return 1;
    }
    return 0;
}
