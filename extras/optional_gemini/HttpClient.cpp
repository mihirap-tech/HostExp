#include "server/HttpClient.h"
#include <cctype>
#include <stdexcept>

namespace {

struct Url {
    bool https = false;
    std::string host;
    int port = 80;
    std::string path = "/";
};

bool parseUrl(const std::string& url, Url& u) {
    const std::size_t p = url.find("://");
    if (p == std::string::npos) return false;
    u.https = url.substr(0, p) == "https";
    const std::string rest = url.substr(p + 3);
    const std::size_t slash = rest.find('/');
    const std::string hostPort = rest.substr(0, slash);
    u.path = slash == std::string::npos ? "/" : rest.substr(slash);
    const std::size_t colon = hostPort.rfind(':');
    if (colon != std::string::npos) {
        u.host = hostPort.substr(0, colon);
        u.port = std::stoi(hostPort.substr(colon + 1));
    } else {
        u.host = hostPort;
        u.port = u.https ? 443 : 80;
    }
    return !u.host.empty();
}

}  // namespace

#ifdef _WIN32

#include <windows.h>
#include <winhttp.h>

namespace {

std::wstring widen(const std::string& s) {
    if (s.empty()) return L"";
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &w[0], n);
    return w;
}

// Closes the WinHTTP handle automatically.
struct Handle {
    HINTERNET h;
    explicit Handle(HINTERNET h = nullptr) : h(h) {}
    ~Handle() { if (h) WinHttpCloseHandle(h); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
};

}  // namespace

HttpResult HttpClient::postJson(const std::string& url,
                                const std::vector<std::pair<std::string, std::string>>& headers,
                                const std::string& body, int timeoutMs) {
    HttpResult r;
    Url u;
    if (!parseUrl(url, u)) {
        r.error = "Bad URL";
        return r;
    }

    Handle session(WinHttpOpen(L"HostExp/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                               WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session.h) {
        r.error = "Could not start WinHTTP (error " + std::to_string(GetLastError()) + ")";
        return r;
    }
    WinHttpSetTimeouts(session.h, timeoutMs, timeoutMs, timeoutMs, timeoutMs);

    Handle conn(WinHttpConnect(session.h, widen(u.host).c_str(), static_cast<INTERNET_PORT>(u.port), 0));
    if (!conn.h) {
        r.error = "Could not connect (error " + std::to_string(GetLastError()) + ")";
        return r;
    }
    Handle req(WinHttpOpenRequest(conn.h, L"POST", widen(u.path).c_str(), nullptr, WINHTTP_NO_REFERER,
                                  WINHTTP_DEFAULT_ACCEPT_TYPES, u.https ? WINHTTP_FLAG_SECURE : 0));
    if (!req.h) {
        r.error = "Could not open request (error " + std::to_string(GetLastError()) + ")";
        return r;
    }

    std::wstring hdr = L"Content-Type: application/json\r\n";
    for (const auto& h : headers) hdr += widen(h.first + ": " + h.second + "\r\n");

    BOOL ok = WinHttpSendRequest(req.h, hdr.c_str(), static_cast<DWORD>(hdr.size()),
                                 const_cast<char*>(body.data()), static_cast<DWORD>(body.size()),
                                 static_cast<DWORD>(body.size()), 0);
    if (ok) ok = WinHttpReceiveResponse(req.h, nullptr);
    if (!ok) {
        r.error = "Network error " + std::to_string(GetLastError());
        return r;
    }

    DWORD status = 0, len = sizeof(status);
    WinHttpQueryHeaders(req.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status, &len, WINHTTP_NO_HEADER_INDEX);
    r.status = static_cast<int>(status);

    for (;;) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(req.h, &avail) || avail == 0) break;
        std::string chunk(avail, '\0');
        DWORD read = 0;
        if (!WinHttpReadData(req.h, &chunk[0], avail, &read) || read == 0) break;
        chunk.resize(read);
        r.body += chunk;
    }
    return r;
}

#else   // Linux / Mac: plain HTTP only

#include "httplib.h"

HttpResult HttpClient::postJson(const std::string& url,
                                const std::vector<std::pair<std::string, std::string>>& headers,
                                const std::string& body, int timeoutMs) {
    HttpResult r;
    Url u;
    if (!parseUrl(url, u)) {
        r.error = "Bad URL";
        return r;
    }
    if (u.https) {
        r.error = "HTTPS is only available in the Windows build";
        return r;
    }
    httplib::Client cli(u.host, u.port);
    cli.set_connection_timeout(timeoutMs / 1000);
    cli.set_read_timeout(timeoutMs / 1000);
    httplib::Headers hs;
    for (const auto& h : headers) hs.emplace(h.first, h.second);
    auto res = cli.Post(u.path, hs, body, "application/json");
    if (!res) {
        r.error = httplib::to_string(res.error());
        return r;
    }
    r.status = res->status;
    r.body = res->body;
    return r;
}

#endif
