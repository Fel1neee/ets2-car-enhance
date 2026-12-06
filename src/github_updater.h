#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <string>
#include "config.h"

namespace github_upd {

inline std::atomic<bool>   g_available{false};
inline std::atomic<bool>   g_dismissed{false};
inline std::atomic<bool>   g_checking{false};
inline std::atomic<double> g_toastStartTime{0.0};
inline char                g_remoteVer[32] = {0};
inline CRITICAL_SECTION    g_verCs{};
inline bool                g_verCsInit = false;

inline std::atomic<bool>   g_stop{false};
inline HANDLE              g_workerThread = nullptr;

inline bool parse_semver(const char* s, int& maj, int& min, int& pat) {
    maj = min = pat = 0;
    if (!s) return false;
    while (*s == 'v' || *s == 'V' || *s == ' ') ++s;
    if (!std::isdigit(static_cast<unsigned char>(*s))) return false;
    int parts[3] = {0, 0, 0};
    int idx = 0;
    while (*s && idx < 3) {
        if (std::isdigit(static_cast<unsigned char>(*s))) {
            parts[idx] = parts[idx] * 10 + (*s - '0');
            ++s;
        } else if (*s == '.') {
            ++idx;
            ++s;
        } else {
            break;
        }
    }
    maj = parts[0]; min = parts[1]; pat = parts[2];
    return true;
}

inline bool is_newer_version(const char* remoteTag, const char* localVer) {
    int r0, r1, r2, l0, l1, l2;
    if (!parse_semver(remoteTag, r0, r1, r2)) return false;
    if (!parse_semver(localVer, l0, l1, l2)) return false;
    if (r0 != l0) return r0 > l0;
    if (r1 != l1) return r1 > l1;
    return r2 > l2;
}

// Parse top-level JSON string value for "tag_name" (ignoring nested objects/body text)
inline bool extract_top_level_tag(const std::string& json, std::string& outTag) {
    int depth = 0;
    bool inStr = false;
    bool esc = false;
    for (size_t i = 0; i < json.size(); ++i) {
        char c = json[i];
        if (esc) { esc = false; continue; }
        if (inStr) {
            if (c == '\\') esc = true;
            else if (c == '"') inStr = false;
            continue;
        }
        if (c == '{') { ++depth; continue; }
        if (c == '}') { --depth; continue; }
        if (c == '"') {
            if (depth == 1 && json.compare(i, 10, "\"tag_name\"") == 0) {
                size_t p = i + 10;
                while (p < json.size() && (json[p] == ' ' || json[p] == '\t' || json[p] == ':')) ++p;
                if (p < json.size() && json[p] == '"') {
                    ++p;
                    size_t end = p;
                    while (end < json.size() && json[end] != '"') {
                        if (json[end] == '\\' && end + 1 < json.size()) ++end;
                        ++end;
                    }
                    if (end < json.size() && end > p) {
                        outTag = json.substr(p, end - p);
                        return true;
                    }
                }
            }
            inStr = true;
        }
    }
    return false;
}

inline DWORD WINAPI worker_proc(LPVOID) {
    g_checking.store(true, std::memory_order_relaxed);

    HINTERNET hSess = WinHttpOpen(
        L"ets2_car_enhance/" PLUGIN_VERSION_STR,
        WINHTTP_ACCESS_TYPE_NO_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS,
        0);
    if (!hSess) {
        g_checking.store(false, std::memory_order_relaxed);
        return 0;
    }
    WinHttpSetTimeouts(hSess, 2000, 2000, 2000, 2000);

    HINTERNET hConn = nullptr;
    HINTERNET hReq  = nullptr;

    if (!g_stop.load(std::memory_order_relaxed)) {
        hConn = WinHttpConnect(hSess, L"api.github.com", INTERNET_DEFAULT_HTTPS_PORT, 0);
    }
    if (hConn && !g_stop.load(std::memory_order_relaxed)) {
        hReq = WinHttpOpenRequest(
            hConn, L"GET",
            L"/repos/Fel1neee/ets2-car-enhance/releases/latest",
            nullptr, WINHTTP_NO_REFERER,
            WINHTTP_DEFAULT_ACCEPT_TYPES,
            WINHTTP_FLAG_SECURE);
    }
    if (hReq && !g_stop.load(std::memory_order_relaxed)) {
        const wchar_t* hdrs = L"User-Agent: ets2-car-enhance/3.0\r\nAccept: application/vnd.github+json\r\n";
        if (WinHttpSendRequest(hReq, hdrs, static_cast<DWORD>(-1), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
            WinHttpReceiveResponse(hReq, nullptr))
        {
            DWORD statusCode = 0;
            DWORD sz = sizeof(statusCode);
            WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &sz, WINHTTP_NO_HEADER_INDEX);
            if (statusCode == 200) {
                std::string body;
                DWORD avail = 0;
                char buf[2048];
                while (!g_stop.load(std::memory_order_relaxed) &&
                       WinHttpQueryDataAvailable(hReq, &avail) && avail > 0 && body.size() < 32768) {
                    DWORD toRead = avail < sizeof(buf) ? avail : sizeof(buf);
                    DWORD read = 0;
                    if (!WinHttpReadData(hReq, buf, toRead, &read) || read == 0) break;
                    body.append(buf, read);
                }
                std::string tag;
                if (!g_stop.load(std::memory_order_relaxed) && extract_top_level_tag(body, tag)) {
                    if (is_newer_version(tag.c_str(), PLUGIN_VERSION_STR)) {
                        const char* clean = (tag[0] == 'v' || tag[0] == 'V') ? (tag.c_str() + 1) : tag.c_str();
                        if (g_verCsInit) {
                            EnterCriticalSection(&g_verCs);
                            std::strncpy(g_remoteVer, clean, sizeof(g_remoteVer) - 1);
                            g_remoteVer[sizeof(g_remoteVer) - 1] = '\0';
                            LeaveCriticalSection(&g_verCs);
                        }
                        g_available.store(true, std::memory_order_release);
                    }
                }
            }
        }
    }

    if (hReq)  WinHttpCloseHandle(hReq);
    if (hConn) WinHttpCloseHandle(hConn);
    WinHttpCloseHandle(hSess);
    g_checking.store(false, std::memory_order_relaxed);
    return 0;
}

inline void start(bool forceManual = false) {
    if (g_stop.load(std::memory_order_acquire) || !g_cfg.allow_net) return;
    if (!forceManual && !g_cfg.check_updates) return;
    if (!g_verCsInit) {
        InitializeCriticalSection(&g_verCs);
        g_verCsInit = true;
    }
    if (g_checking.load(std::memory_order_relaxed)) return;
    if (g_workerThread) {
        if (WaitForSingleObject(g_workerThread, 0) == WAIT_TIMEOUT) return;
        CloseHandle(g_workerThread);
        g_workerThread = nullptr;
    }
    g_workerThread = CreateThread(nullptr, 0, worker_proc, nullptr, 0, nullptr);
}

inline void stop() {
    g_stop.store(true, std::memory_order_release);
    if (g_workerThread) {
        // Wait up to 2.5s cleanly; never forcefully close WinHTTP handles from another thread!
        if (WaitForSingleObject(g_workerThread, 2500) == WAIT_TIMEOUT) {
            // Detached exit guard: leave g_verCs alive until process exit
            CloseHandle(g_workerThread);
            g_workerThread = nullptr;
            return;
        }
        CloseHandle(g_workerThread);
        g_workerThread = nullptr;
    }
    if (g_verCsInit) {
        DeleteCriticalSection(&g_verCs);
        g_verCsInit = false;
    }
}

inline void get_remote_ver(char* out, size_t outSz) {
    if (!out || outSz == 0) return;
    out[0] = '\0';
    if (g_stop.load(std::memory_order_acquire) || !g_verCsInit) return;
    EnterCriticalSection(&g_verCs);
    std::strncpy(out, g_remoteVer, outSz - 1);
    out[outSz - 1] = '\0';
    LeaveCriticalSection(&g_verCs);
}

} // namespace github_upd
