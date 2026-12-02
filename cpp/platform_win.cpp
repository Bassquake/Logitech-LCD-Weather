// Windows implementations of the platform functions in common.hpp.
#include "common.hpp"
#include <winhttp.h>

std::wstring widen(const std::string &s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}

std::string narrow(const std::wstring &w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}

std::wstring envVar(const wchar_t *name) {
    DWORD n = GetEnvironmentVariableW(name, nullptr, 0);
    if (!n) return L"";
    std::wstring v(n, 0);
    n = GetEnvironmentVariableW(name, &v[0], n);
    v.resize(n);
    return v;
}

static std::wstring appDir(const wchar_t *var) {
    std::wstring base = envVar(var);
    std::wstring dir = (base.empty() ? L"." : base) + L"\\Weather";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

std::wstring configPath() { return appDir(L"APPDATA") + L"\\config.json"; }
std::wstring logDir() { return appDir(L"LOCALAPPDATA"); }

unsigned long long fileTime(const std::wstring &path) {
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &a)) return 0;
    return ((unsigned long long)a.ftLastWriteTime.dwHighDateTime << 32) | a.ftLastWriteTime.dwLowDateTime;
}

bool readFile(const std::wstring &path, std::string &out) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    out.clear();
    char buf[8192];
    DWORD got = 0;
    BOOL ok;
    while ((ok = ReadFile(h, buf, sizeof buf, &got, nullptr)) && got && out.size() < (8u << 20))
        out.append(buf, got);
    CloseHandle(h);
    return ok != 0;
}

// Written to a temporary file first so a reader never sees half a file.
bool writeFile(const std::wstring &path, const std::string &data) {
    std::wstring tmp = path + L".tmp";
    HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD put = 0;
    BOOL ok = WriteFile(h, data.data(), (DWORD)data.size(), &put, nullptr) && put == data.size();
    CloseHandle(h);
    return ok && MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
}

std::string envString(const char *name) { return narrow(envVar(widen(name).c_str())); }

std::wstring logFile(const char *name) { return logDir() + L"\\" + widen(name); }

// ---- log file
void appendLog(const std::string &line) {
    std::wstring path = logDir() + L"\\weather.log";
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &a) && a.nFileSizeLow > (1u << 20))
        MoveFileExW(path.c_str(), (path + L".old").c_str(), MOVEFILE_REPLACE_EXISTING);
    HANDLE h = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                           OPEN_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    const std::string text = line + "\r\n";
    DWORD put;
    WriteFile(h, text.data(), (DWORD)text.size(), &put, nullptr);
    CloseHandle(h);
}

// ---- HTTPS (WinHTTP, part of Windows)
HttpResponse httpsGet(const std::string &url, const std::vector<std::string> &headers, bool secret) {
    HttpResponse r;
    std::wstring wurl = widen(url);
    URL_COMPONENTS u = {};
    u.dwStructSize = sizeof u;
    u.dwHostNameLength = u.dwUrlPathLength = u.dwExtraInfoLength = (DWORD)-1;
    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &u) || u.nScheme != INTERNET_SCHEME_HTTPS) {
        r.error = "bad URL";
        return r;
    }
    std::wstring host(u.lpszHostName, u.dwHostNameLength);
    std::wstring path(u.lpszUrlPath, u.dwUrlPathLength + u.dwExtraInfoLength);

    HINTERNET ses = nullptr, con = nullptr, req = nullptr;
    auto fail = [&](const char *what) { r.status = 0; r.error = format("%s failed (error %lu)", what, GetLastError()); };
    do {
        ses = WinHttpOpen(L"LCDWeather/1.0 (personal LCD applet)", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                          WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (!ses) { fail("WinHttpOpen"); break; }
        WinHttpSetTimeouts(ses, 20000, 20000, 20000, 20000);
        con = WinHttpConnect(ses, host.c_str(), u.nPort, 0);
        if (!con) { fail("connect"); break; }
        req = WinHttpOpenRequest(con, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                 WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
        if (!req) { fail("request"); break; }
        DWORD decompress = WINHTTP_DECOMPRESSION_FLAG_GZIP;   // gzip only: WinHTTP chokes on some "deflate"
        WinHttpSetOption(req, WINHTTP_OPTION_DECOMPRESSION, &decompress, sizeof decompress);
        if (secret) {
            DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
            WinHttpSetOption(req, WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof never);
        }
        std::wstring extra;
        for (const auto &h : headers) extra += widen(h) + L"\r\n";
        if (!WinHttpSendRequest(req, extra.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : extra.c_str(),
                                extra.empty() ? 0 : (DWORD)-1, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
            !WinHttpReceiveResponse(req, nullptr)) {
            fail("network request");
            break;
        }
        DWORD status = 0, len = sizeof status;
        WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                            &status, &len, WINHTTP_NO_HEADER_INDEX);
        r.status = (int)status;
        for (;;) {
            char buf[16384];
            DWORD got = 0;
            if (!WinHttpReadData(req, buf, sizeof buf, &got)) { fail("reading response"); break; }
            if (!got) break;
            r.body.append(buf, got);
            if (r.body.size() > (8u << 20)) { r.status = 0; r.error = "response too large"; break; }
        }
        if (r.status && r.status != 200) r.error = format("HTTP %d", r.status);
    } while (false);
    if (req) WinHttpCloseHandle(req);
    if (con) WinHttpCloseHandle(con);
    if (ses) WinHttpCloseHandle(ses);
    return r;
}
