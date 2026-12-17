#include "server/GeminiClient.h"
#include "server/HttpClient.h"
#include "json.hpp"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <stdexcept>

using json = nlohmann::json;

namespace {

std::string trim(const std::string& s) {
    const std::size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    const std::size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

std::string envOrEmpty(const char* name) {
    const char* v = std::getenv(name);
    return v ? trim(v) : "";
}

}  // namespace

GeminiClient::GeminiClient(const std::vector<std::string>& keyFiles) : keyFiles(keyFiles), modelIndex(0) {}

std::string GeminiClient::currentKey() const {
    const std::string fromEnv = envOrEmpty("GEMINI_API_KEY");
    if (!fromEnv.empty()) return fromEnv;
    for (const std::string& file : keyFiles) {
        std::ifstream in(file);
        std::string line;
        if (in && std::getline(in, line) && !trim(line).empty()) return trim(line);
    }
    return "";
}

std::string GeminiClient::baseUrl() const {
    const std::string custom = envOrEmpty("GEMINI_BASE_URL");   // used for testing against a mock
    return custom.empty() ? "https://generativelanguage.googleapis.com" : custom;
}

std::vector<std::string> GeminiClient::modelList() const {
    const std::string custom = envOrEmpty("GEMINI_MODEL");
    if (!custom.empty()) return {custom};
    // Newest first; if a model is unavailable for the key, the next one is tried automatically.
    return {"gemini-3.8-flash", "gemini-2.5-flash", "gemini-2.5-flash-lite"};
}

bool GeminiClient::isConfigured() const { return !currentKey().empty(); }
bool GeminiClient::keyFromEnvironment() const { return !envOrEmpty("GEMINI_API_KEY").empty(); }
const std::string& GeminiClient::activeModel() const { return activeModelName; }

void GeminiClient::saveKey(const std::string& rawKey) {
    const std::string key = trim(rawKey);
    if (key.empty()) {
        for (const std::string& file : keyFiles) std::remove(file.c_str());
        return;
    }
    if (key.size() < 20 || key.size() > 200 || key.find_first_of(" \t\r\n\"'") != std::string::npos) {
        throw std::invalid_argument("That doesn't look like a Gemini API key. Copy it again from Google AI Studio.");
    }
    std::ofstream out(keyFiles.front(), std::ios::trunc);
    if (!out) throw std::runtime_error("Could not save the key. Make sure the 'config' folder exists.");
    out << key << "\n";
}

std::string GeminiClient::ask(const std::string& systemPrompt, const std::vector<Turn>& history,
                              const std::string& message) {
    const std::string key = currentKey();
    if (key.empty()) throw std::runtime_error("No Gemini key is set.");

    // Gemini wants turns that start with the user and alternate; tidy the history up.
    json contents = json::array();
    std::string lastRole;
    auto addTurn = [&](const std::string& role, const std::string& text) {
        if (text.empty()) return;
        if (contents.empty() && role != "user") return;
        if (role == lastRole) {
            contents.back()["parts"][0]["text"] = contents.back()["parts"][0]["text"].get<std::string>() + "\n" + text;
            return;
        }
        json turn = json::object();
        turn["role"] = role;
        turn["parts"] = json::array();
        turn["parts"].push_back({{"text", text}});
        contents.push_back(turn);
        lastRole = role;
    };
    for (const Turn& t : history) addTurn(t.role == "model" ? "model" : "user", t.text);
    addTurn("user", message);

    json body = json::object();
    body["system_instruction"] = {{"parts", json::array({json{{"text", systemPrompt}}})}};
    body["contents"] = contents;
    body["generationConfig"] = {{"temperature", 0.4}};
    const std::string payload = body.dump();

    const std::vector<std::string> models = modelList();
    int lastStatus = 0;
    std::string lastMessage;

    for (std::size_t attempt = 0; attempt < models.size(); ++attempt) {
        const std::size_t idx = (modelIndex + attempt) % models.size();
        const std::string url = baseUrl() + "/v1beta/models/" + models[idx] + ":generateContent";
        HttpResult res = HttpClient::postJson(url, {{"x-goog-api-key", key}}, payload, 30000);

        if (res.status == 0) {
            throw std::runtime_error("Could not reach Gemini. Check your internet connection.");
        }

        json j = json::parse(res.body, nullptr, false);
        if (res.status == 200 && !j.is_discarded()) {
            std::string text;
            if (j.contains("candidates") && j["candidates"].is_array() && !j["candidates"].empty()) {
                const json& parts = j["candidates"][0]["content"]["parts"];
                if (parts.is_array()) {
                    for (const json& p : parts) {
                        if (p.contains("text") && p["text"].is_string()) text += p["text"].get<std::string>();
                    }
                }
            }
            text = trim(text);
            if (text.empty()) {
                throw std::runtime_error("Gemini did not return an answer for that. Try rephrasing.");
            }
            modelIndex = idx;
            activeModelName = models[idx];
            return text;
        }

        lastStatus = res.status;
        lastMessage.clear();
        if (!j.is_discarded() && j.contains("error") && j["error"].contains("message") &&
            j["error"]["message"].is_string()) {
            lastMessage = j["error"]["message"].get<std::string>();
        }

        const bool keyProblem = res.status == 401 || res.status == 403 ||
                                (res.status == 400 && lastMessage.find("API key") != std::string::npos);
        if (keyProblem) {
            throw std::runtime_error("Gemini rejected the API key. Paste it again in Settings.");
        }
        if (res.status >= 500) {
            throw std::runtime_error("Gemini is busy right now. Try again in a moment.");
        }
        // 404 (unknown model), 429 (this model's free limit used up) or a model-specific 400:
        // try the next model in the list.
    }

    if (lastStatus == 429) {
        throw std::runtime_error("Gemini's free limit is used up for now. Wait a minute and try again.");
    }
    throw std::runtime_error("Gemini could not answer (code " + std::to_string(lastStatus) + "). " +
                             lastMessage.substr(0, 120));
}
