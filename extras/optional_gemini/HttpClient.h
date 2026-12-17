#ifndef HTTPCLIENT_H
#define HTTPCLIENT_H

#include <string>
#include <utility>
#include <vector>

struct HttpResult {
    int status = 0;          // 0 = the request never got an answer
    std::string body;
    std::string error;       // only set when status == 0
};

// Minimal "send JSON, get JSON" client.
// Windows: uses the built-in WinHTTP library, so HTTPS works with no extra DLLs.
// Other systems: plain http:// only (enough for testing against a local mock).
class HttpClient {
public:
    static HttpResult postJson(const std::string& url,
                               const std::vector<std::pair<std::string, std::string>>& headers,
                               const std::string& body, int timeoutMs = 30000);
};

#endif
