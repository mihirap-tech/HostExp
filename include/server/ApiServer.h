#ifndef APISERVER_H
#define APISERVER_H

#include <map>
#include <memory>
#include <mutex>
#include <string>
#include "app/AppData.h"
#include "managers/DatabaseManager.h"
#include "managers/RecoveryManager.h"
#include "models/Student.h"

// Web layer: turns HTTP requests from the browser into calls on the managers.
// It contains NO business rules - the managers do all the work.
class ApiServer {
private:
    DatabaseManager& db;
    RecoveryManager recovery;                                   // "forgot password" security questions
    std::map<std::string, std::unique_ptr<Student>> students;   // username -> student
    std::map<std::string, std::unique_ptr<AppData>> store;      // username -> that student's managers
    std::map<std::string, std::string> sessions;                // login token -> username
    std::mutex mutex;                                           // one request at a time

    struct Throttle {                                           // wrong-attempt counter (brute-force guard)
        int fails = 0;
        long long until = 0;                                    // locked until this time (seconds since 1970)
    };
    std::map<std::string, Throttle> throttles;

public:
    explicit ApiServer(DatabaseManager& db);

    std::size_t studentCount() const;

    // Serves the API and the files in webRoot. Blocks until the server stops.
    // Returns false if the port could not be opened.
    bool run(const std::string& host, int port, const std::string& webRoot);
};

#endif
