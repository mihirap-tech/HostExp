#include "managers/SettingsManager.h"
#include "managers/DatabaseManager.h"

SettingsManager::SettingsManager(DatabaseManager* db, const std::string& owner)
    : db(db), owner(owner), geminiAllowed(false) {
    if (db) db->loadAiConsent(owner, geminiAllowed);
}

bool SettingsManager::isGeminiAllowed() const { return geminiAllowed; }

void SettingsManager::setGeminiAllowed(bool allowed) {
    if (db) db->saveAiConsent(owner, allowed);
    geminiAllowed = allowed;
}
