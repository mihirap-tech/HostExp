#ifndef GEMINICLIENT_H
#define GEMINICLIENT_H

#include <string>
#include <vector>

// Talks to Google's Gemini (Flash) API. The key never leaves the server and is never shown to
// users. It comes from the GEMINI_API_KEY environment variable, or from a key file that only
// the developer sets (hostexp.exe --set-key ...).
class GeminiClient {
public:
    struct Turn {
        std::string role;   // "user" or "model"
        std::string text;
    };

private:
    std::vector<std::string> keyFiles;   // the first one is where saveKey() writes
    std::size_t modelIndex;           // last model that worked (tried first next time)
    std::string activeModelName;

    std::string currentKey() const;
    std::string baseUrl() const;
    std::vector<std::string> modelList() const;

public:
    explicit GeminiClient(const std::vector<std::string>& keyFiles);

    bool isConfigured() const;
    bool keyFromEnvironment() const;
    void saveKey(const std::string& key);   // empty string removes the saved key
    const std::string& activeModel() const;

    // Returns the model's answer. Throws std::runtime_error with a friendly message on any failure.
    std::string ask(const std::string& systemPrompt, const std::vector<Turn>& history,
                    const std::string& message);
};

#endif
