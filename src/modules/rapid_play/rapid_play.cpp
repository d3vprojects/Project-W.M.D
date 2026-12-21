#include "modules/rapid_play/rapid_play.h"

#include "core/addresses.h"
#include "core/core_qol.h"
#include "core/mod_registry.h"
#include "modules/smart_ai/smart_ai.h"
#include "modules/weapon_fusion/weapon_fusion.h"
#include "modules/wild_modes/wild_modes.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace projectwmd {
namespace rapid_play {

namespace {

// ============================================================================
// Ghidra-Verified Worms W.M.D (Win32 x86, base 0x00400000) Addresses & Offsets
// ============================================================================

#define ADDR_VTABLE_TURNLOGIC_UPD    (projectwmd::addr::Get().vt_turnlogic_upd)
#define ADDR_TURNLOGIC_UPD_ORIG      (projectwmd::addr::Get().fn_turnlogic_upd_orig)
#define ADDR_TURNLOGIC_ADVANCE_REACT (projectwmd::addr::Get().fn_turnlogic_adv_react)
#define ADDR_TURNLOGIC_IS_BUSY       (projectwmd::addr::Get().fn_turnlogic_is_busy)

// TurnLogic struct offsets
constexpr size_t OFF_TL_MAIN_STATE    = 0x48; // int32_t (0x10 = kMainState_WaitReactions)
constexpr size_t OFF_TL_SUB_STATE     = 0x4C; // int32_t (1 = kSubState_PreApplyDamageDelay)
constexpr size_t OFF_TL_SUB_TIMER     = 0x60; // float countdown timer in kSubState_PreApplyDamageDelay
constexpr size_t OFF_TL_PRE_DMG_DELAY = 0xA8; // float configured PreApplyDamageDelay

#define ADDR_CRATE_DROP_HEIGHT_CALL  (projectwmd::addr::Get().cs_crate_drop_height)
#define ADDR_CRATE_DROP_SPEED_CALL   (projectwmd::addr::Get().cs_crate_drop_speed)
#define ADDR_READ_SCRIPT_FLOAT_ORIG  (projectwmd::addr::Get().fn_read_script_float)

using OrigTurnLogicUpdateFn   = float   (__stdcall*)(void* turnLogic, float dt);
using TurnLogicAdvanceReactFn = void    (__fastcall*)(void* turnLogic, void* edx);
using OrigReadScriptFloatFn   = float   (__cdecl*)(void* script, const char* key, int a3, int a4, int a5);

const ModRegistry* g_registry = nullptr;
LogFn g_log = nullptr;
uint32_t g_skipCount = 0;

struct RapidSettings {
    bool enabled       = false;
    bool fastDrops     = true;
    bool skipReactions = true;
    bool skipDelays    = true;
};

bool IsBoolEnabled(const std::string& val) {
    return val != "false" && val != "FALSE" && val != "OFF" && val != "Off" && val != "off" && val != "0";
}

RapidSettings ReadSettings() {
    RapidSettings out{};
    if (!g_registry || projectwmd::core_qol::IsOnlineSafeMode()) return out;

    const int count = g_registry->Count();
    const ModEntry* mod = nullptr;
    for (int i = 0; i < count; ++i) {
        const ModEntry* e = g_registry->Get(i);
        if (e && e->id == "projectwmd_core") {
            mod = e;
            break;
        }
    }
    if (!mod || !mod->enabled) {
        out.enabled = false;
        return out;
    }

    out.enabled       = true;
    out.fastDrops     = IsBoolEnabled(mod->GetSettingValue("fast_drops"));
    out.skipReactions = IsBoolEnabled(mod->GetSettingValue("skip_reactions"));
    out.skipDelays    = IsBoolEnabled(mod->GetSettingValue("skip_delays"));
    return out;
}

float __cdecl Hook_ReadDropHeight(void* script, const char* key, int a3, int a4, int a5) {
    auto orig = reinterpret_cast<OrigReadScriptFloatFn>(ADDR_READ_SCRIPT_FLOAT_ORIG);
    float val = orig(script, key, a3, a4, a5);
    const RapidSettings cfg = ReadSettings();
    if (cfg.enabled && cfg.fastDrops && val > 0.0f) {
        const float faster = val * 0.45f;
        if (g_log) g_log("[RapidPlay] ParachuteDropHeight %.1f -> %.1f", val, faster);
        return faster;
    }
    return val;
}

float __cdecl Hook_ReadDropSpeed(void* script, const char* key, int a3, int a4, int a5) {
    auto orig = reinterpret_cast<OrigReadScriptFloatFn>(ADDR_READ_SCRIPT_FLOAT_ORIG);
    float val = orig(script, key, a3, a4, a5);
    const RapidSettings cfg = ReadSettings();
    if (cfg.enabled && cfg.fastDrops && val > 0.0f) {
        const float faster = val * 3.0f;
        if (g_log) g_log("[RapidPlay] ParachuteDropSpeed %.1f -> %.1f", val, faster);
        return faster;
    }
    return val;
}

float __stdcall Hook_TurnLogic_Update(void* turnLogic, float dt) {
    const RapidSettings cfg = ReadSettings();

    if (turnLogic && cfg.enabled) {
        auto* bytes = static_cast<uint8_t*>(turnLogic);

        // 1) Skip PreApplyDamageDelay countdown (subState == 1)
        if (cfg.skipDelays) {
            int32_t subState = 0;
            std::memcpy(&subState, bytes + OFF_TL_SUB_STATE, sizeof(int32_t));
            if (subState == 1) {
                float timer = 0.0f;
                std::memcpy(&timer, bytes + OFF_TL_SUB_TIMER, sizeof(float));
                if (timer > 0.02f) {
                    const float fastTimer = 0.0f;
                    std::memcpy(bytes + OFF_TL_SUB_TIMER, &fastTimer, sizeof(float));
                }
            }
        }
    }

    auto orig = reinterpret_cast<OrigTurnLogicUpdateFn>(ADDR_TURNLOGIC_UPD_ORIG);
    const float ret = orig(turnLogic, dt);

    // Tick active custom game modes (e.g. Wild Modes -> Gun Game / Russian Roulette), Weapon Fusion & Core Solo Sandbox
    int32_t curMainState = -1;
    if (turnLogic) {
        std::memcpy(&curMainState, static_cast<const uint8_t*>(turnLogic) + OFF_TL_MAIN_STATE, sizeof(int32_t));
    }
    projectwmd::wild_modes::OnTurnLogicTick(curMainState);
    projectwmd::smart_ai::OnTurnLogicTick();
    if (turnLogic) {
        projectwmd::core_qol::OnTurnLogicTick(turnLogic);
        projectwmd::weapon_fusion::OnTurnLogicTick(turnLogic, curMainState);
    }

    if (turnLogic && cfg.enabled && cfg.skipReactions) {
        auto* bytes = static_cast<uint8_t*>(turnLogic);
        int32_t mainState = 0;
        std::memcpy(&mainState, bytes + OFF_TL_MAIN_STATE, sizeof(int32_t));
        // kMainState_WaitReactions == 0x10 -> finish waiting for worm speech/reactions immediately
        if (mainState == 0x10) {
            auto advance = reinterpret_cast<TurnLogicAdvanceReactFn>(ADDR_TURNLOGIC_ADVANCE_REACT);
            advance(turnLogic, nullptr);
            ++g_skipCount;
            if (g_log && g_skipCount <= 8) {
                g_log("[RapidPlay] Skipped WaitReactions #%u", g_skipCount);
            }
        }
    }

    return ret;
}

} // namespace

void Init(const ModRegistry* registry, LogFn logFn) {
    g_registry = registry;
    g_log = logFn;
}

bool InstallHooks(PatchCallSiteFn patchCallSite, PatchVtableEntryFn patchVtableEntry) {
    if (!patchCallSite || !patchVtableEntry) return false;

    const bool okH  = patchCallSite(ADDR_CRATE_DROP_HEIGHT_CALL, nullptr, reinterpret_cast<void*>(&Hook_ReadDropHeight));
    const bool okS  = patchCallSite(ADDR_CRATE_DROP_SPEED_CALL,  nullptr, reinterpret_cast<void*>(&Hook_ReadDropSpeed));
    const bool okTL = patchVtableEntry(ADDR_VTABLE_TURNLOGIC_UPD, ADDR_TURNLOGIC_UPD_ORIG, reinterpret_cast<void*>(&Hook_TurnLogic_Update));

    if (g_log) {
        g_log("[RapidPlay] Hooks installed: DropHeight=%d DropSpeed=%d TurnLogic=%d", okH, okS, okTL);
    }
    return okH && okS && okTL;
}

} // namespace rapid_play
} // namespace projectwmd
