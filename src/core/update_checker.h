#pragma once

#include <string>

namespace projectwmd {
namespace update_checker {

using LogFn = void(*)(const char* fmt, ...);

inline constexpr const char* kCurrentVersion = "0.6.0";

struct Status {
    bool        checked         = false;
    bool        updateAvailable = false;
    std::string currentVersion  = kCurrentVersion;
    std::string latestVersion;
    std::string releaseUrl;
    std::string notes;
};

// Launches a non-blocking background thread to check mtdevdev/ProjectWMD-Releases/main/manifest.json.
// Fails silently when offline or unreachable (3s timeout).
void StartAsyncCheck(LogFn logFn, void* gameHwnd = nullptr);

// Thread-safe snapshot of the latest check result.
Status GetStatus();

// Opens the release page in the user's default browser (if available).
void OpenReleasePage();

} // namespace update_checker
} // namespace projectwmd
