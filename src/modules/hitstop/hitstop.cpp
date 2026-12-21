#include "modules/hitstop/hitstop.h"

#include "core/addresses.h"
#include "core/core_qol.h"
#include "core/lua_runtime.h"
#include "core/mod_registry.h"
#include "modules/weapon_fusion/weapon_fusion.h"
#include "modules/wild_modes/wild_modes.h"

#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace projectwmd {
namespace hitstop {

namespace {

// ============================================================================
// Ghidra-Verified Worms W.M.D (Win32 x86, base 0x00400000) Addresses & Offsets
// ============================================================================

#define ADDR_STEP_PARTICLES_CALLSITE (projectwmd::addr::Get().cs_step_particles)
#define ADDR_STEP_PARTICLES_ORIG     (projectwmd::addr::Get().fn_step_particles_orig)
#define ADDR_RUN_SIMTREE_CALLSITE    (projectwmd::addr::Get().cs_run_simtree)
#define ADDR_RUN_SIMTREE_ORIG        (projectwmd::addr::Get().fn_run_simtree_orig)
#define ADDR_VTABLE_WORM_ADDDAMAGE   (projectwmd::addr::Get().vt_worm_adddamage)
#define ADDR_WORM_ADDDAMAGE_ORIG     (projectwmd::addr::Get().fn_worm_adddamage_orig)
#define ADDR_VTABLE_WORM_IMPULSE     (projectwmd::addr::Get().vt_worm_impulse)
#define ADDR_WORM_IMPULSE_ORIG       (projectwmd::addr::Get().fn_worm_impulse_orig)
#define ADDR_HEALTH_XOR_KEY          (projectwmd::addr::Get().g_xor_key)
constexpr size_t    OFF_WORM_HEALTH_XOR         = 0x44;
constexpr size_t    OFF_WORM_MASS               = 0x2E8;
#define ADDR_CAMERAMAN_SINGLETON     (projectwmd::addr::Get().g_cameraman)
constexpr size_t    OFF_CAM_SHAKE_OFF_X         = 0x13C;
constexpr size_t    OFF_CAM_SHAKE_OFF_Y         = 0x140;
constexpr size_t    OFF_CAM_SHAKE_OFF_Z         = 0x144;
constexpr size_t    OFF_CAM_DIRTY_FLAG          = 0x2E5;

using OrigStepParticlesFn = void    (__cdecl*)(float dt);
using OrigRunSimTreeFn    = void    (__fastcall*)(void* taskMan, void* edx, void* rootTask);
using OrigWormAddDamageFn = void    (__fastcall*)(void* worm, void* edx, int damage, uint32_t arg2);
using OrigWormImpulseFn   = uint8_t (__fastcall*)(void* worm, void* edx, float ix, float iy, float rot);

enum class Phase : uint8_t {
    Idle = 0,
    Freeze,
    SlowMo,
    EaseOut
};

struct HitstopSettings {
    bool  enabled         = false;
    float freezeSec       = 0.085f;
    float slowMoSec       = 0.52f;
    float easeOutSec      = 0.22f;
    float slowMoScale     = 0.28f;
    int   damageThreshold = 35;
    float launchThreshold = 26.0f;
    bool  lethalTrigger   = true;
    bool  impactJolt      = true;
    float cooldownSec     = 2.0f;
};

const ModRegistry* g_registry = nullptr;
LogFn g_log = nullptr;

// High-resolution wall-clock timing
LARGE_INTEGER g_qpcFreq        = {};
LARGE_INTEGER g_lastQpc        = {};
bool          g_qpcInitialized = false;

// Choreography runtime state
Phase    g_phase          = Phase::Idle;
float    g_phaseElapsed   = 0.0f;
float    g_freezeDur      = 0.085f;
float    g_slowMoDur      = 0.52f;
float    g_easeOutDur     = 0.22f;
float    g_slowMoScale    = 0.28f;
float    g_curTimeScale   = 1.0f;
float    g_joltStrength   = 1.0f;
float    g_tickAccum      = 0.0f;
double   g_lastTriggerSec = -100.0;
uint32_t g_rngState       = 0xA5A5F00Du;
uint32_t g_triggerCount   = 0;

bool IsBoolEnabled(const std::string& val) {
    return val != "false" && val != "FALSE" && val != "OFF" && val != "Off" && val != "off" && val != "0";
}

float FastRandSigned() {
    uint32_t x = g_rngState;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g_rngState = x;
    return (static_cast<float>(x & 0x00FFFFFFu) / 8388607.5f) - 1.0f;
}

double GetWallTimeSec() {
    if (!g_qpcInitialized) {
        QueryPerformanceFrequency(&g_qpcFreq);
        QueryPerformanceCounter(&g_lastQpc);
        g_qpcInitialized = true;
    }
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    if (g_qpcFreq.QuadPart <= 0) return 0.0;
    return static_cast<double>(now.QuadPart) / static_cast<double>(g_qpcFreq.QuadPart);
}

float StepWallDeltaSec() {
    if (!g_qpcInitialized) {
        QueryPerformanceFrequency(&g_qpcFreq);
        QueryPerformanceCounter(&g_lastQpc);
        g_qpcInitialized = true;
        return 0.016f;
    }
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    float dt = 0.016f;
    if (g_qpcFreq.QuadPart > 0) {
        dt = static_cast<float>(static_cast<double>(now.QuadPart - g_lastQpc.QuadPart) /
                                static_cast<double>(g_qpcFreq.QuadPart));
    }
    g_lastQpc = now;
    if (!std::isfinite(dt) || dt < 0.0f) dt = 0.0f;
    if (dt > 0.10f) dt = 0.10f;
    return dt;
}

HitstopSettings ReadSettings() {
    HitstopSettings out{};
    if (!g_registry || projectwmd::core_qol::IsOnlineSafeMode()) return out;

    const int count = g_registry->Count();
    const ModEntry* mod = nullptr;
    for (int i = 0; i < count; ++i) {
        const ModEntry* entry = g_registry->Get(i);
        if (entry && entry->id == "hitstop") {
            mod = entry;
            break;
        }
    }
    if (!mod || !mod->enabled) {
        out.enabled = false;
        return out;
    }

    out.enabled = true;

    const std::string preset = mod->GetSettingValue("preset");
    if (preset == "Subtle") {
        out.freezeSec   = 0.055f;
        out.slowMoSec   = 0.35f;
        out.easeOutSec  = 0.18f;
        out.slowMoScale = 0.40f;
    } else if (preset == "Dramatic") {
        out.freezeSec   = 0.115f;
        out.slowMoSec   = 0.72f;
        out.easeOutSec  = 0.28f;
        out.slowMoScale = 0.20f;
    } else {
        out.freezeSec   = 0.085f;
        out.slowMoSec   = 0.52f;
        out.easeOutSec  = 0.22f;
        out.slowMoScale = 0.28f;
    }

    const std::string sens = mod->GetSettingValue("sensitivity");
    if (sens == "All Solid Hits") {
        out.damageThreshold = 25;
        out.launchThreshold = 20.0f;
    } else if (sens == "Massive Only") {
        out.damageThreshold = 55;
        out.launchThreshold = 36.0f;
    } else {
        out.damageThreshold = 35;
        out.launchThreshold = 26.0f;
    }

    out.lethalTrigger = IsBoolEnabled(mod->GetSettingValue("lethal_trigger"));
    out.impactJolt    = IsBoolEnabled(mod->GetSettingValue("impact_jolt"));

    const std::string cd = mod->GetSettingValue("cooldown");
    if (cd == "Short") {
        out.cooldownSec = 1.0f;
    } else if (cd == "Long") {
        out.cooldownSec = 3.5f;
    } else {
        out.cooldownSec = 2.0f;
    }

    return out;
}

void ApplyFreezeCameraJolt(float progress, float strength) {
    void* cam = *reinterpret_cast<void* const*>(ADDR_CAMERAMAN_SINGLETON);
    if (!cam) return;

    auto* camBytes = static_cast<uint8_t*>(cam);
    const float env = std::clamp(1.0f - progress * 0.65f, 0.25f, 1.0f);
    const float amp = 52.0f * strength * env;
    const float offX = FastRandSigned() * amp;
    const float offY = FastRandSigned() * amp;
    const float offZ = -48.0f * strength * env;

    // Only write shake offset + dirty flag; CameraMan::PreRender applies it safely on the render pass!
    std::memcpy(camBytes + OFF_CAM_SHAKE_OFF_X, &offX, sizeof(float));
    std::memcpy(camBytes + OFF_CAM_SHAKE_OFF_Y, &offY, sizeof(float));
    std::memcpy(camBytes + OFF_CAM_SHAKE_OFF_Z, &offZ, sizeof(float));
    camBytes[OFF_CAM_DIRTY_FLAG] = 1;
}

void ClearFreezeCameraJolt() {
    void* cam = *reinterpret_cast<void* const*>(ADDR_CAMERAMAN_SINGLETON);
    if (!cam) return;

    auto* camBytes = static_cast<uint8_t*>(cam);
    const float zero = 0.0f;
    std::memcpy(camBytes + OFF_CAM_SHAKE_OFF_X, &zero, sizeof(float));
    std::memcpy(camBytes + OFF_CAM_SHAKE_OFF_Y, &zero, sizeof(float));
    std::memcpy(camBytes + OFF_CAM_SHAKE_OFF_Z, &zero, sizeof(float));
    camBytes[OFF_CAM_DIRTY_FLAG] = 1;
}

void TriggerChoreography(const HitstopSettings& cfg, float intensityScale, bool isLethal, const char* reason, int dmg, float dv) {
    const double nowSec = GetWallTimeSec();

    if (g_phase != Phase::Idle) {
        if (isLethal && g_phase != Phase::Freeze) {
            g_slowMoDur = std::max(g_slowMoDur, cfg.slowMoSec * 1.25f);
        }
        return;
    }

    if ((nowSec - g_lastTriggerSec) < static_cast<double>(cfg.cooldownSec)) {
        if (!isLethal || (nowSec - g_lastTriggerSec) < static_cast<double>(cfg.cooldownSec) * 0.45) {
            return;
        }
    }

    const float mult = std::clamp(intensityScale * (isLethal ? 1.25f : 1.0f), 0.80f, 1.45f);
    g_phase          = Phase::Freeze;
    g_phaseElapsed   = 0.0f;
    g_freezeDur      = cfg.freezeSec * std::clamp(mult, 0.85f, 1.30f);
    g_slowMoDur      = cfg.slowMoSec * mult;
    g_easeOutDur     = cfg.easeOutSec;
    g_slowMoScale    = isLethal ? std::max(0.18f, cfg.slowMoScale * 0.85f) : cfg.slowMoScale;
    g_curTimeScale   = 0.0f;
    g_joltStrength   = mult;
    g_tickAccum      = 0.0f;
    g_lastTriggerSec = nowSec;

    ++g_triggerCount;
    if (g_log && g_triggerCount <= 16) {
        g_log("[Hitstop] Trigger #%u (%s%s) dmg=%d dv=%.1f -> freeze=%.0fms slowmo=%.0fms@%.2fx",
              g_triggerCount, reason, isLethal ? "+KILL" : "", dmg, dv,
              g_freezeDur * 1000.0f, g_slowMoDur * 1000.0f, g_slowMoScale);
    }
}

void __fastcall Hook_Worm_AddPendingDamage(void* worm, void* edx, int damage, uint32_t arg2) {
    if (damage > 0) {
        damage = core_qol::ScaleIncomingDamage(damage);
        damage = wild_modes::ScaleMonarchDamage(damage);
    }

    int hpBefore = 0;
    if (worm && damage > 0) {
        uint32_t encHp = 0;
        std::memcpy(&encHp, static_cast<const uint8_t*>(worm) + OFF_WORM_HEALTH_XOR, sizeof(uint32_t));
        const uint32_t key = *reinterpret_cast<const uint32_t*>(ADDR_HEALTH_XOR_KEY);
        hpBefore = static_cast<int>(encHp ^ key);
    }

    auto orig = reinterpret_cast<OrigWormAddDamageFn>(ADDR_WORM_ADDDAMAGE_ORIG);
    orig(worm, edx, damage, arg2);

    if (!worm || damage <= 0) return;

    // Require at least 15 dmg for a kill trigger so tiny 3-dmg fire embers never spam Hitstop
    const bool isLethal = (damage >= 15 && hpBefore > 0 && hpBefore <= 500 && (hpBefore - damage) <= 0);
    const bool wormDied = (hpBefore > 0 && hpBefore <= 500 && (hpBefore - damage) <= 0);
    weapon_fusion::OnWormDamaged(worm, damage, wormDied);
    wild_modes::OnWormDamaged(worm, damage, wormDied);
    lua_runtime::DispatchWormDamage(damage, isLethal);

    const HitstopSettings cfg = ReadSettings();
    if (!cfg.enabled) return;

    const bool isHeavy  = (damage >= cfg.damageThreshold);

    if ((cfg.lethalTrigger && isLethal) || isHeavy) {
        const float scale = std::clamp(static_cast<float>(damage) / 55.0f, 0.85f, 1.35f);
        TriggerChoreography(cfg, scale, isLethal, "damage", damage, 0.0f);
    }
}

uint8_t __fastcall Hook_Worm_ApplyImpulse(void* worm, void* edx, float ix, float iy, float rot) {
    wild_modes::ScaleMonarchImpulse(worm, &ix, &iy);
    auto orig = reinterpret_cast<OrigWormImpulseFn>(ADDR_WORM_IMPULSE_ORIG);
    const uint8_t applied = orig(worm, edx, ix, iy, rot);

    if (!worm || applied == 0) return applied;

    float mass = 1.0f;
    std::memcpy(&mass, static_cast<const uint8_t*>(worm) + OFF_WORM_MASS, sizeof(float));
    if (!std::isfinite(mass) || mass <= 0.001f) mass = 1.0f;

    const float dvx = ix / mass;
    const float dvy = iy / mass;
    const float dv  = std::sqrt(dvx * dvx + dvy * dvy);
    if (std::isfinite(dv)) {
        lua_runtime::DispatchWormImpulse(ix, iy, dv);
    }

    const HitstopSettings cfg = ReadSettings();
    if (!cfg.enabled) return applied;

    if (std::isfinite(dv) && dv >= cfg.launchThreshold) {
        const float scale = std::clamp(dv / 40.0f, 0.85f, 1.35f);
        TriggerChoreography(cfg, scale, false, "launch", 0, dv);
    }

    return applied;
}

void __cdecl Hook_StepParticles(float dt) {
    auto orig = reinterpret_cast<OrigStepParticlesFn>(ADDR_STEP_PARTICLES_ORIG);
    if (g_phase == Phase::Idle) {
        orig(dt);
        return;
    }
    orig(dt * g_curTimeScale);
}

void __fastcall Hook_TaskMan_RunSimTree(void* taskMan, void* edx, void* rootTask) {
    auto orig = reinterpret_cast<OrigRunSimTreeFn>(ADDR_RUN_SIMTREE_ORIG);

    const float realDt = StepWallDeltaSec();
    const HitstopSettings cfg = ReadSettings();

    if (!cfg.enabled) {
        if (g_phase != Phase::Idle) {
            if (g_phase == Phase::Freeze && cfg.impactJolt) {
                ClearFreezeCameraJolt();
            }
            Reset();
        }
        orig(taskMan, edx, rootTask);
        return;
    }

    if (g_phase == Phase::Idle) {
        g_curTimeScale = 1.0f;
        orig(taskMan, edx, rootTask);
        return;
    }

    g_phaseElapsed += realDt;

    if (g_phase == Phase::Freeze) {
        g_curTimeScale = 0.0f;
        if (cfg.impactJolt) {
            const float prog = (g_freezeDur > 0.001f) ? (g_phaseElapsed / g_freezeDur) : 1.0f;
            ApplyFreezeCameraJolt(prog, g_joltStrength);
        }

        if (g_phaseElapsed >= g_freezeDur) {
            if (cfg.impactJolt) {
                ClearFreezeCameraJolt();
            }
            g_phase = Phase::SlowMo;
            g_phaseElapsed = 0.0f;
            g_curTimeScale = g_slowMoScale;
            g_tickAccum = 1.0f;
        }
        return;
    }

    float timeScale = 1.0f;
    if (g_phase == Phase::SlowMo) {
        timeScale = g_slowMoScale;
        if (g_phaseElapsed >= g_slowMoDur) {
            g_phase = Phase::EaseOut;
            g_phaseElapsed = 0.0f;
        }
    } else if (g_phase == Phase::EaseOut) {
        const float u = std::clamp((g_easeOutDur > 0.001f) ? (g_phaseElapsed / g_easeOutDur) : 1.0f, 0.0f, 1.0f);
        const float eased = 1.0f - (1.0f - u) * (1.0f - u);
        timeScale = g_slowMoScale + (1.0f - g_slowMoScale) * eased;
        if (u >= 1.0f) {
            g_phase = Phase::Idle;
            g_phaseElapsed = 0.0f;
            g_curTimeScale = 1.0f;
            g_tickAccum = 0.0f;
            orig(taskMan, edx, rootTask);
            return;
        }
    }

    g_curTimeScale = timeScale;
    g_tickAccum += timeScale;
    if (g_tickAccum >= 1.0f) {
        g_tickAccum -= 1.0f;
        orig(taskMan, edx, rootTask);
    }
}

} // namespace

void Init(const ModRegistry* registry, LogFn logFn) {
    g_registry = registry;
    g_log = logFn;
    Reset();
}

void Reset() {
    g_phase        = Phase::Idle;
    g_phaseElapsed = 0.0f;
    g_curTimeScale = 1.0f;
    g_tickAccum    = 0.0f;
}

bool InstallHooks(PatchCallSiteFn patchCallSite, PatchVtableEntryFn patchVtableEntry) {
    if (!patchCallSite || !patchVtableEntry) return false;

    const bool okPart = patchCallSite(
        ADDR_STEP_PARTICLES_CALLSITE,
        nullptr,
        reinterpret_cast<void*>(&Hook_StepParticles));
    const bool okSim = patchCallSite(
        ADDR_RUN_SIMTREE_CALLSITE,
        nullptr,
        reinterpret_cast<void*>(&Hook_TaskMan_RunSimTree));
    const bool okDmg = patchVtableEntry(
        ADDR_VTABLE_WORM_ADDDAMAGE,
        ADDR_WORM_ADDDAMAGE_ORIG,
        reinterpret_cast<void*>(&Hook_Worm_AddPendingDamage));
    const bool okImp = patchVtableEntry(
        ADDR_VTABLE_WORM_IMPULSE,
        ADDR_WORM_IMPULSE_ORIG,
        reinterpret_cast<void*>(&Hook_Worm_ApplyImpulse));

    if (g_log) {
        g_log("[Hitstop] Hooks installed: Particles=%d SimTree=%d WormDamage=%d WormImpulse=%d",
              okPart, okSim, okDmg, okImp);
    }
    return okPart && okSim && okDmg && okImp;
}

void TriggerExternalHitstop(float freezeSec, float slowScale, float slowSec) {
    HitstopSettings custom{};
    custom.enabled     = true;
    custom.freezeSec   = std::clamp(freezeSec, 0.0f, 0.35f);
    custom.slowMoScale = std::clamp(slowScale, 0.08f, 1.0f);
    custom.slowMoSec   = std::clamp(slowSec, 0.0f, 2.0f);
    custom.easeOutSec  = 0.20f;
    custom.cooldownSec = 0.15f;
    custom.impactJolt  = true;
    TriggerChoreography(custom, 1.0f, false, "lua", 0, 0.0f);
}

float GetCurrentIntensity() {
    switch (g_phase) {
        case Phase::Freeze:  return 1.0f;
        case Phase::SlowMo:  return 0.45f;
        case Phase::EaseOut: return 0.20f;
        default:             return 0.0f;
    }
}

} // namespace hitstop
} // namespace projectwmd
