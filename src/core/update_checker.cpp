#include "core/update_checker.h"

#include <windows.h>
#include <shellapi.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>

namespace projectwmd {
namespace update_checker {

namespace {

// Dynamic WinHTTP types (avoids hard import dependency on winhttp.dll)
using HINTERNET = void*;
constexpr DWORD kWinHttpAccessDefaultProxy = 0;
constexpr DWORD kWinHttpFlagSecure         = 0x00800000;
constexpr WORD  kInternetDefaultHttpsPort  = 443;

using WinHttpOpenFn            = HINTERNET (WINAPI*)(LPCWSTR, DWORD, LPCWSTR, LPCWSTR, DWORD);
using WinHttpSetTimeoutsFn     = BOOL      (WINAPI*)(HINTERNET, int, int, int, int);
using WinHttpConnectFn         = HINTERNET (WINAPI*)(HINTERNET, LPCWSTR, WORD, DWORD);
using WinHttpOpenRequestFn     = HINTERNET (WINAPI*)(HINTERNET, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR*, DWORD);
using WinHttpSendRequestFn     = BOOL      (WINAPI*)(HINTERNET, LPCWSTR, DWORD, LPVOID, DWORD, DWORD, DWORD_PTR);
using WinHttpReceiveResponseFn = BOOL      (WINAPI*)(HINTERNET, LPVOID);
using WinHttpReadDataFn        = BOOL      (WINAPI*)(HINTERNET, LPVOID, DWORD, LPDWORD);
using WinHttpCloseHandleFn     = BOOL      (WINAPI*)(HINTERNET);

std::mutex         g_mutex;
Status             g_status{};
LogFn              g_log = nullptr;
HWND               g_hwnd = nullptr;
std::atomic<bool>  g_started{ false };

std::string ExtractJsonString(const std::string& json, const char* key) {
    std::string needle = std::string("\"") + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return {};
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return {};
    pos = json.find('"', pos + 1);
    if (pos == std::string::npos) return {};
    ++pos;
    std::string out;
    out.reserve(64);
    while (pos < json.size() && json[pos] != '"') {
        if (json[pos] == '\\' && pos + 1 < json.size()) {
            ++pos;
            char esc = json[pos];
            if (esc == 'n') out.push_back(' ');
            else out.push_back(esc);
        } else {
            out.push_back(json[pos]);
        }
        ++pos;
    }
    return out;
}

bool ParseSemver(const std::string& s, int& maj, int& min, int& pat) {
    maj = min = pat = 0;
    const char* p = s.c_str();
    if (*p == 'v' || *p == 'V') ++p;
    int count = std::sscanf(p, "%d.%d.%d", &maj, &min, &pat);
    return count >= 2;
}

bool IsNewerVersion(const std::string& remote, const std::string& local) {
    int rMaj = 0, rMin = 0, rPat = 0;
    int lMaj = 0, lMin = 0, lPat = 0;
    if (!ParseSemver(remote, rMaj, rMin, rPat)) return false;
    if (!ParseSemver(local, lMaj, lMin, lPat)) return false;
    if (rMaj != lMaj) return rMaj > lMaj;
    if (rMin != lMin) return rMin > lMin;
    return rPat > lPat;
}

std::string FetchManifestHttps() {
    HMODULE hWinHttp = LoadLibraryA("winhttp.dll");
    if (!hWinHttp) return {};

    auto pOpen            = reinterpret_cast<WinHttpOpenFn>(reinterpret_cast<void*>(GetProcAddress(hWinHttp, "WinHttpOpen")));
    auto pSetTimeouts     = reinterpret_cast<WinHttpSetTimeoutsFn>(reinterpret_cast<void*>(GetProcAddress(hWinHttp, "WinHttpSetTimeouts")));
    auto pConnect         = reinterpret_cast<WinHttpConnectFn>(reinterpret_cast<void*>(GetProcAddress(hWinHttp, "WinHttpConnect")));
    auto pOpenRequest     = reinterpret_cast<WinHttpOpenRequestFn>(reinterpret_cast<void*>(GetProcAddress(hWinHttp, "WinHttpOpenRequest")));
    auto pSendRequest     = reinterpret_cast<WinHttpSendRequestFn>(reinterpret_cast<void*>(GetProcAddress(hWinHttp, "WinHttpSendRequest")));
    auto pReceiveResponse = reinterpret_cast<WinHttpReceiveResponseFn>(reinterpret_cast<void*>(GetProcAddress(hWinHttp, "WinHttpReceiveResponse")));
    auto pReadData        = reinterpret_cast<WinHttpReadDataFn>(reinterpret_cast<void*>(GetProcAddress(hWinHttp, "WinHttpReadData")));
    auto pCloseHandle     = reinterpret_cast<WinHttpCloseHandleFn>(reinterpret_cast<void*>(GetProcAddress(hWinHttp, "WinHttpCloseHandle")));

    if (!pOpen || !pConnect || !pOpenRequest || !pSendRequest || !pReceiveResponse || !pReadData || !pCloseHandle) {
        FreeLibrary(hWinHttp);
        return {};
    }

    std::string body;
    HINTERNET hSession = pOpen(L"ProjectWMD-Updater/0.6", kWinHttpAccessDefaultProxy, nullptr, nullptr, 0);
    if (hSession) {
        if (pSetTimeouts) {
            pSetTimeouts(hSession, 3000, 3000, 3000, 3000);
        }
        HINTERNET hConnect = pConnect(hSession, L"raw.githubusercontent.com", kInternetDefaultHttpsPort, 0);
        if (hConnect) {
            HINTERNET hRequest = pOpenRequest(
                hConnect,
                L"GET",
                L"/mtdevdev/ProjectWMD-Releases/main/manifest.json",
                nullptr,
                nullptr,
                nullptr,
                kWinHttpFlagSecure);
            if (hRequest) {
                if (pSendRequest(hRequest, nullptr, 0, nullptr, 0, 0, 0) &&
                    pReceiveResponse(hRequest, nullptr)) {
                    char buf[2048];
                    DWORD readBytes = 0;
                    while (body.size() < 16384 && pReadData(hRequest, buf, sizeof(buf), &readBytes) && readBytes > 0) {
                        body.append(buf, readBytes);
                    }
                }
                pCloseHandle(hRequest);
            }
            pCloseHandle(hConnect);
        }
        pCloseHandle(hSession);
    }

    FreeLibrary(hWinHttp);
    return body;
}

DWORD WINAPI CheckThreadProc(LPVOID) {
    const std::string body = FetchManifestHttps();
    if (body.empty()) {
        if (g_log) g_log("[UpdateChecker] Offline or manifest unreachable (skipped).");
        std::lock_guard<std::mutex> lock(g_mutex);
        g_status.checked = true;
        return 0;
    }

    const std::string remoteVer  = ExtractJsonString(body, "version");
    const std::string releaseUrl = ExtractJsonString(body, "release_url");
    const std::string notes      = ExtractJsonString(body, "notes");

    if (remoteVer.empty()) {
        if (g_log) g_log("[UpdateChecker] Invalid manifest payload (skipped).");
        std::lock_guard<std::mutex> lock(g_mutex);
        g_status.checked = true;
        return 0;
    }

    const bool newer = IsNewerVersion(remoteVer, kCurrentVersion);
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_status.checked         = true;
        g_status.updateAvailable = newer;
        g_status.latestVersion   = remoteVer;
        g_status.releaseUrl      = releaseUrl.empty()
            ? "https://github.com/mtdevdev/ProjectWMD-Releases/releases/latest"
            : releaseUrl;
        g_status.notes           = notes;
    }

    if (newer) {
        if (g_log) {
            g_log("[UpdateChecker] Update available: v%s -> v%s (%s)",
                  kCurrentVersion, remoteVer.c_str(), releaseUrl.c_str());
        }
        if (g_hwnd && IsWindow(g_hwnd)) {
            char title[192];
            std::snprintf(title, sizeof(title),
                          "Worms W.M.D [ProjectWMD v%s — Update v%s available!]",
                          kCurrentVersion, remoteVer.c_str());
            SetWindowTextA(g_hwnd, title);
        }
    } else if (g_log) {
        g_log("[UpdateChecker] Up to date (v%s, remote=v%s).", kCurrentVersion, remoteVer.c_str());
    }

    return 0;
}

} // namespace

void StartAsyncCheck(LogFn logFn, void* gameHwnd) {
    if (g_started.exchange(true)) return;
    g_log  = logFn;
    g_hwnd = reinterpret_cast<HWND>(gameHwnd);
    HANDLE hThread = CreateThread(nullptr, 0, &CheckThreadProc, nullptr, 0, nullptr);
    if (hThread) {
        CloseHandle(hThread);
    }
}

Status GetStatus() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_status;
}

void OpenReleasePage() {
    const Status st = GetStatus();
    const std::string url = st.releaseUrl.empty()
        ? "https://github.com/mtdevdev/ProjectWMD-Releases/releases/latest"
        : st.releaseUrl;
    ShellExecuteA(nullptr, "open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

} // namespace update_checker
} // namespace projectwmd
