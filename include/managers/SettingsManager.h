#ifndef SETTINGSMANAGER_H
#define SETTINGSMANAGER_H

#include <string>

class DatabaseManager;

// A student's own choices. Right now: do they allow Budget buddy to use the Gemini AI?
// The default is NO - nothing is sent to the AI until the student turns it on.
class SettingsManager {
private:
    DatabaseManager* db;
    std::string owner;
    bool geminiAllowed;

public:
    explicit SettingsManager(DatabaseManager* db = nullptr, const std::string& owner = "");

    bool isGeminiAllowed() const;
    void setGeminiAllowed(bool allowed);
};

#endif
