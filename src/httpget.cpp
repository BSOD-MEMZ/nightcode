#include "httpget.hpp"

#include <windows.h>
#include <winhttp.h>

#include <algorithm>
#include <cstdlib>

namespace nc {
namespace {

struct UrlParts {
    bool secure = true;
    std::wstring host;
    INTERNET_PORT port = INTERNET_DEFAULT_HTTPS_PORT;
    std::wstring path;  // path + query, always begins with '/'
};

std::wstring widen(const std::string &text) {
    if (text.empty()) return {};
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                         nullptr, 0);
    if (size <= 0) return {};
    std::wstring out(static_cast<size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size);
    return out;
}

std::string narrow(const std::wstring &text) {
    if (text.empty()) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                         nullptr, 0, nullptr, nullptr);
    if (size <= 0) return {};
    std::string out(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size,
                        nullptr, nullptr);
    return out;
}

bool parseUrl(const std::string &url, UrlParts *parts, std::string *error) {
    size_t start = 0;
    if (url.rfind("https://", 0) == 0) {
        start = 8;
        parts->secure = true;
        parts->port = INTERNET_DEFAULT_HTTPS_PORT;
    } else if (url.rfind("http://", 0) == 0) {
        start = 7;
        parts->secure = false;
        parts->port = INTERNET_DEFAULT_HTTP_PORT;
    } else {
        if (error) *error = "只支持 http/https URL: " + url;
        return false;
    }
    const size_t slash = url.find('/', start);
    const std::string authority =
        url.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
    if (authority.empty()) {
        if (error) *error = "URL 没有主机名: " + url;
        return false;
    }
    const size_t colon = authority.find(':');
    const std::string host = authority.substr(0, colon);
    if (host.empty()) {
        if (error) *error = "URL 没有主机名: " + url;
        return false;
    }
    parts->host = widen(host);
    if (colon != std::string::npos) {
        parts->port = static_cast<INTERNET_PORT>(std::atoi(authority.c_str() + colon + 1));
    }
    parts->path = slash == std::string::npos ? L"/" : widen(url.substr(slash));
    return true;
}

std::string lastErrorText(const char *what) {
    return std::string(what) + " (Win32 " + std::to_string(GetLastError()) + ")";
}

}  // namespace

HttpGetResult httpGet(const std::string &url, int timeoutMs, size_t maxBytes) {
    HttpGetResult result;
    UrlParts parts;
    if (!parseUrl(url, &parts, &result.error)) return result;

    HINTERNET session = WinHttpOpen(L"NightCode-Extensions/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                    WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) {
        result.error = lastErrorText("WinHttpOpen 失败");
        return result;
    }
    WinHttpSetTimeouts(session, timeoutMs, timeoutMs, timeoutMs, timeoutMs);
    // Follow every redirect, including the cross-host one raw.githubusercontent.com
    // answers with. The body is read after the final hop, so `finalUrl` is honest.
    DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(session, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof(policy));

    HINTERNET connect = WinHttpConnect(session, parts.host.c_str(), parts.port, 0);
    if (!connect) {
        result.error = lastErrorText("WinHttpConnect 失败");
        WinHttpCloseHandle(session);
        return result;
    }
    DWORD flags = parts.secure ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET request =
        WinHttpOpenRequest(connect, L"GET", parts.path.c_str(), nullptr, WINHTTP_NO_REFERER,
                           WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!request) {
        result.error = lastErrorText("WinHttpOpenRequest 失败");
        WinHttpCloseHandle(connect);
        WinHttpCloseHandle(session);
        return result;
    }
    // GitHub's raw hosts answer 403 to a request with no User-Agent.
    const wchar_t *headers = L"User-Agent: NightCode/1.0\r\nAccept: application/json, */*\r\n";
    bool sent = WinHttpSendRequest(request, headers, static_cast<DWORD>(-1L), WINHTTP_NO_REQUEST_DATA,
                                   0, 0, 0) != 0;
    if (sent) sent = WinHttpReceiveResponse(request, nullptr) != 0;
    if (!sent) {
        result.error = lastErrorText("HTTP 请求失败");
        WinHttpCloseHandle(request);
        WinHttpCloseHandle(connect);
        WinHttpCloseHandle(session);
        return result;
    }

    DWORD status = 0;
    DWORD statusSize = sizeof(status);
    WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX);
    result.status = static_cast<int>(status);

    wchar_t finalUrl[2048]{};
    DWORD finalSize = sizeof(finalUrl) - sizeof(wchar_t);
    if (WinHttpQueryOption(request, WINHTTP_OPTION_URL, finalUrl, &finalSize) && finalSize > 0) {
        result.finalUrl = narrow(std::wstring(finalUrl));
    }

    std::string body;
    for (;;) {
        DWORD available = 0;
        if (!WinHttpQueryDataAvailable(request, &available)) {
            result.error = lastErrorText("读取响应失败");
            break;
        }
        if (available == 0) break;
        if (body.size() + available > maxBytes) {
            result.error = "响应超过大小上限";
            break;
        }
        const size_t offset = body.size();
        body.resize(offset + available);
        DWORD read = 0;
        if (!WinHttpReadData(request, body.data() + offset, available, &read)) {
            result.error = lastErrorText("读取响应失败");
            break;
        }
        body.resize(offset + read);
        if (read == 0) break;
    }

    WinHttpCloseHandle(request);
    WinHttpCloseHandle(connect);
    WinHttpCloseHandle(session);

    if (result.error.empty()) {
        if (status >= 200 && status < 300) {
            result.ok = true;
            result.body = std::move(body);
        } else {
            result.error = "HTTP " + std::to_string(status);
        }
    }
    return result;
}

}  // namespace nc
