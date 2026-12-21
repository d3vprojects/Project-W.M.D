#include "modules/restored_content/restored_content.h"

#include "core/addresses.h"
#include "core/core_qol.h"
#include "core/mod_registry.h"

#include <cstdint>
#include <cstring>

namespace projectwmd {
namespace restored_content {

namespace {

// ============================================================================
// Ghidra-Verified Worms W.M.D (Win32 x86, base 0x00400000) Addresses & Offsets
// ============================================================================

#define ADDR_PARSE_PLATFORM_ORIG  (projectwmd::addr::Get().fn_parse_platform)
#define ADDR_PRIZE_GOLDEN_BAZOOKA (projectwmd::addr::Get().g_prize_gold_bazooka)
#define ADDR_PRIZE_SILVER_GRENADE (projectwmd::addr::Get().g_prize_silv_grenade)

using OrigParsePlatformFn = uint32_t (__cdecl*)(const char* platformStr);

const ModRegistry* g_registry = nullptr;
LogFn g_log = nullptr;
uint32_t g_unlockedPlatformCount = 0;

struct RestoredSettings {
    bool enabled            = false;
    bool platformExclusives = true;
    bool goldenWeapons      = false;
};

bool IsBoolEnabled(const std::string& val) {
    return val != "false" && val != "FALSE" && val != "OFF" && val != "Off" && val != "off" && val != "0";
}

RestoredSettings ReadSettings() {
    RestoredSettings out{};
    if (!g_registry || projectwmd::core_qol::IsOnlineSafeMode()) return out;

    const int count = g_registry->Count();
    const ModEntry* core = nullptr;
    for (int i = 0; i < count; ++i) {
        const ModEntry* e = g_registry->Get(i);
        if (e && e->id == "projectwmd_core") {
            core = e;
            break;
        }
    }
    if (!core || !core->enabled) {
        out.enabled = false;
        return out;
    }

    out.enabled            = true;
    out.platformExclusives = IsBoolEnabled(core->GetSettingValue("platform_exclusives"));
    out.goldenWeapons      = IsBoolEnabled(core->GetSettingValue("golden_weapons"));
    return out;
}

uint32_t __cdecl Hook_ParseExclusivePlatform(const char* platformStr) {
    const RestoredSettings cfg = ReadSettings();
    if (cfg.enabled && cfg.platformExclusives) {
        if (platformStr && platformStr[0] != '\0') {
            ++g_unlockedPlatformCount;
            if (g_log && g_unlockedPlatformCount <= 12) {
                g_log("[RestoredContent] Unlocked platform-exclusive entry #%u ('%s' -> ALL)",
                      g_unlockedPlatformCount, platformStr);
            }
        }
        return 4u; // ALL_PLATFORMS
    }
    auto orig = reinterpret_cast<OrigParsePlatformFn>(ADDR_PARSE_PLATFORM_ORIG);
    return orig(platformStr);
}

} // namespace

void Init(const ModRegistry* registry, LogFn logFn) {
    g_registry = registry;
    g_log = logFn;
}

void SyncRuntimeFlags() {
    if (!ADDR_PRIZE_GOLDEN_BAZOOKA || !ADDR_PRIZE_SILVER_GRENADE) return;
    const RestoredSettings cfg = ReadSettings();
    const uint8_t wantGolden = (cfg.enabled && cfg.goldenWeapons) ? 1u : 0u;
    *reinterpret_cast<uint8_t*>(ADDR_PRIZE_GOLDEN_BAZOOKA) = wantGolden;
    *reinterpret_cast<uint8_t*>(ADDR_PRIZE_SILVER_GRENADE) = wantGolden;
}

bool InstallHooks(PatchCallSiteFn patchCallSite) {
    if (!patchCallSite) return false;

    const auto& callsites = projectwmd::addr::Get().cs_parse_platform_all;
    int patched = 0;
    for (uintptr_t cs : callsites) {
        if (patchCallSite(cs, nullptr, reinterpret_cast<void*>(&Hook_ParseExclusivePlatform))) {
            ++patched;
        }
    }

    if (g_log) {
        g_log("[RestoredContent] Hooks installed: Plat=%d/%u", patched, static_cast<unsigned>(callsites.size()));
    }
    return !callsites.empty() && patched == static_cast<int>(callsites.size());
}

} // namespace restored_content
} // namespace projectwmd
