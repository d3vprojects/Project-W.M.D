#include "modules/camera_shake/camera_shake.h"

#include "core/addresses.h"
#include "core/core_qol.h"
#include "core/lua_runtime.h"
#include "core/mod_registry.h"
#include "modules/visual_remaster/visual_remaster.h"
#include "modules/wild_modes/wild_modes.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace projectwmd {
namespace camera_shake {

namespace {

// ============================================================================
// Ghidra-Verified Worms W.M.D (Win32 x86, base 0x00400000) Addresses & Offsets
// ============================================================================

#define ADDR_EXPLOSION_COPY_CALLSITE  (projectwmd::addr::Get().cs_explosion_copy)
#define ADDR_EXPLOSION_COPY_ORIG      (projectwmd::addr::Get().fn_explosion_copy_orig)
#define ADDR_CAM_UPDATESHAKE_CALLSITE (projectwmd::addr::Get().cs_cam_updateshake)
#define ADDR_CAM_UPDATESHAKE_ORIG     (projectwmd::addr::Get().fn_cam_updateshake_orig)
#define ADDR_CAM_GET_TRACKABLE_CS     (projectwmd::addr::Get().cs_cam_get_trackable)
#define ADDR_CAM_GET_TRACKABLE_ORIG   (projectwmd::addr::Get().fn_cam_get_trackable_orig)
#define ADDR_MISSILE_BASEUPD_CALLSITE (projectwmd::addr::Get().cs_missile_baseupd)
#define ADDR_BASEPAYLOAD_UPDATE_ORIG  (projectwmd::addr::Get().fn_basepayload_upd_orig)
#define ADDR_CAMERAMAN_SINGLETON      (projectwmd::addr::Get().g_cameraman)
#define ADDR_FRAME_DT                 (projectwmd::addr::Get().g_frame_dt)

// ExplosionDesc struct offsets (0x104 bytes, verified via FUN_00703AC0)
constexpr size_t OFF_EXPL_POS_X            = 0x10; // float EpicentreX (physics coords)
constexpr size_t OFF_EXPL_POS_Y            = 0x14; // float EpicentreY (world Y = -EpicentreY)
constexpr size_t OFF_EXPL_LAND_GOUGE_RAD   = 0x1C; // float LandGougeRadius
constexpr size_t OFF_EXPL_SHOCK_RANGE_MAX  = 0x2C; // float ShockRangeMax
constexpr size_t OFF_EXPL_SHOCK_DAMAGE_MAX = 0x34; // float ShockDamageMax
constexpr size_t OFF_EXPL_PUSH_FORCE_MAX   = 0x44; // float PushForceMax

// BasePayload struct offsets (verified via FUN_008D1060, FUN_008D19C0, FUN_008CDAD0, FUN_008CDBF0)
constexpr size_t OFF_PAYLOAD_FLAGS          = 0x70;  // uint32_t (bit 0 = active, bit 1 = dead/inactive)
constexpr size_t OFF_PAYLOAD_POS_X          = 0x2A8; // float physics X
constexpr size_t OFF_PAYLOAD_POS_Y          = 0x2AC; // float physics Y (world Y = -physY)
constexpr size_t OFF_PAYLOAD_VEL_X          = 0x2C0; // float physics velX (units/tick)
constexpr size_t OFF_PAYLOAD_VEL_Y          = 0x2C4; // float physics velY (units/tick, >0 = falling down)
constexpr size_t OFF_PAYLOAD_DROPSOUND_FLAG = 0x8F8; // uint8_t DropSound trigger flag
constexpr size_t OFF_PAYLOAD_DROPSOUND_NAME = 0xCA0; // const char* DropSound FMOD event name

// CameraMan struct offsets (verified via FUN_00806570, FUN_008027F0 & FUN_00805830)
constexpr size_t OFF_CAM_LERP_1       = 0x114; // float camera tracking lerp factor (0..1)
constexpr size_t OFF_CAM_LERP_2       = 0x118; // float camera secondary lerp factor (0..1)
constexpr size_t OFF_CAM_EYE_X        = 0x124; // float real camera eye X
constexpr size_t OFF_CAM_EYE_Y        = 0x128; // float real camera eye Y
constexpr size_t OFF_CAM_EYE_Z        = 0x12C; // float real camera eye Z (zoom distance)
constexpr size_t OFF_CAM_SHAKE_OFF_X  = 0x13C; // float temporary render-only shake X
constexpr size_t OFF_CAM_SHAKE_OFF_Y  = 0x140; // float temporary render-only shake Y
constexpr size_t OFF_CAM_SHAKE_OFF_Z  = 0x144; // float temporary render-only shake Z (zoom punch)
constexpr size_t OFF_CAM_MANUAL_TIMER = 0x1A0; // float manual camera elapsed timer (verified via cs_cam_updateshake)
constexpr size_t OFF_CAM_TRACK_SPEED  = 0x1B0; // float camera tracking move speed
constexpr size_t OFF_CAM_MIN_Z        = 0x28C; // float closest zoom Z
constexpr size_t OFF_CAM_MAX_Z        = 0x290; // float farthest zoom Z
constexpr size_t OFF_CAM_SHAKE_STATE  = 0x2CC; // int32_t vanilla shake state (0=off, 1=hold, 2=fade)
constexpr size_t OFF_CAM_DIRTY_FLAG   = 0x2E5; // uint8_t m_bDirtyCamera -> triggers ApplyCameraToScene
constexpr size_t OFF_CAM_TRACK_MODE   = 0x7F4; // int32_t m_trackingMode (0=snap, 1=soft follow, 2=manual)

using OrigExplosionCopyFn     = void* (__fastcall*)(void* dst, void* edx, const void* src);
using OrigUpdateShakeFn       = void  (__fastcall*)(void* cam, void* edx);
using OrigGetTrackableFn      = void* (__fastcall*)(void* activityMan, void* edx, int32_t minInterest, int32_t* outCount, int32_t maxInterest);
using OrigBasePayloadUpdateFn = float (__stdcall*)(void* payload, float dt);
using OrigLaserStateFn        = void  (__fastcall*)(void* gadget, void* edx, void* timeCtx);

constexpr int kMaxIncomingSlots = 24;

struct IncomingSlot {
    void*    payload       = nullptr;
    float    fallTime      = 0.0f;  // continuous time spent descending fast
    float    worldX        = 0.0f;
    float    worldY        = 0.0f;
    float    downSpeed     = 0.0f;  // physics velY (>0 = falling down)
    bool     whistleHint   = false; // true if DropSound name explicitly indicates whistle/drop
    uint32_t lastSeenFrame = 0;
};

const ModRegistry* g_registry = nullptr;
LogFn g_log = nullptr;

// Runtime camera shake state (accessed on game main thread)
float        g_trauma          = 0.0f;  // [0.0, 1.35] additive explosion trauma
float        g_incomingRumble  = 0.0f;  // [0.0, 1.0] smoothed incoming-projectile rumble
float        g_shakeTime       = 0.0f;  // continuous phase accumulator (never resets on new blasts)
float        g_kickX           = 0.0f;  // brief directional impulse X (world units)
float        g_kickY           = 0.0f;  // brief directional impulse Y (world units)
bool         g_wasShaking      = false; // ensures one final dirty flag when shake ends
uint32_t     g_rngState        = 0x9E3779B9u;
uint32_t     g_frameCounter    = 0;
uint32_t     g_explosionCount  = 0;
uint32_t     g_incomingCount   = 0;
IncomingSlot g_incomingSlots[kMaxIncomingSlots] = {};
float        g_omgRumble       = 0.0f;
uint32_t     g_omgLastTick     = 0;

// Cached vanilla baselines for reversible camera control overrides
void*        g_lastCamPtr             = nullptr;
bool         g_hasSavedMaxZ           = false;
float        g_savedVanillaMaxZ       = 0.0f;
float        g_lastAppliedMaxZ        = 0.0f;
bool         g_hasSavedMinZ           = false;
float        g_savedVanillaMinZ       = 0.0f;
float        g_lastAppliedMinZ        = 0.0f;
bool         g_hasSavedTrackSpeed     = false;
float        g_savedVanillaTrackSpeed = 0.0f;
float        g_lastAppliedTrackSpeed  = 0.0f;
bool         g_hasSavedLerp1          = false;
float        g_savedVanillaLerp1      = 0.0f;
float        g_lastAppliedLerp1       = 0.0f;
bool         g_hasSavedLerp2          = false;
float        g_savedVanillaLerp2      = 0.0f;
float        g_lastAppliedLerp2       = 0.0f;
bool         g_loggedBadTrackMode     = false;

enum class ManualHoldMode {
    Vanilla,
    Sec5,
    Sec15,
    Never
};

struct ShakeSettings {
    bool           enabled         = false;
    float          intensityMult   = 1.0f;
    float          decayRate       = 2.1f;
    bool           distanceFalloff = true;
    bool           incomingShake   = true;
    ManualHoldMode manualHold      = ManualHoldMode::Vanilla;
    int32_t        minInterest     = 3; // InterestEnum::kInterest_Lowest (vanilla)
    float          zoomOutMult     = 1.0f;
    float          zoomInMult      = 1.0f;
    float          trackSpeedMult  = 1.0f;
    float          smoothLerpMult  = 1.0f;
};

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

bool ContainsAsciiInsensitive(const char* haystack, const char* needle) {
    if (!haystack || !needle || !*needle) return false;
    const size_t nLen = std::strlen(needle);
    for (const char* p = haystack; *p; ++p) {
        size_t i = 0;
        while (i < nLen && p[i]) {
            char a = p[i];
            char b = needle[i];
            if (a >= 'A' && a <= 'Z') a = static_cast<char>(a + 32);
            if (b >= 'A' && b <= 'Z') b = static_cast<char>(b + 32);
            if (a != b) break;
            ++i;
        }
        if (i == nLen) return true;
    }
    return false;
}

float ComputeDistanceFactor(float worldX, float worldY, bool useFalloff, float* outDirX = nullptr, float* outDirY = nullptr) {
    float distFactor = 1.0f;
    float dirX = FastRandSigned();
    float dirY = FastRandSigned();

    void* cam = *reinterpret_cast<void* const*>(ADDR_CAMERAMAN_SINGLETON);
    if (cam) {
        const auto* camBytes = static_cast<const uint8_t*>(cam);
        float camX = 0.0f;
        float camY = 0.0f;
        std::memcpy(&camX, camBytes + OFF_CAM_EYE_X, sizeof(float));
        std::memcpy(&camY, camBytes + OFF_CAM_EYE_Y, sizeof(float));

        const float dx = worldX - camX;
        const float dy = worldY - camY;
        const float dist = std::sqrt(dx * dx + dy * dy);

        if (dist > 1.0f) {
            dirX = dx / dist;
            dirY = dy / dist;
        }

        if (useFalloff) {
            constexpr float kInnerRadius = 1200.0f;
            constexpr float kFalloffSpan = 3500.0f;
            if (dist > kInnerRadius) {
                const float t = (dist - kInnerRadius) / kFalloffSpan;
                distFactor = 1.0f / (1.0f + t * t * 2.0f);
                distFactor = std::clamp(distFactor, 0.30f, 1.0f);
            }
        }
    }

    if (outDirX) *outDirX = dirX;
    if (outDirY) *outDirY = dirY;
    return distFactor;
}

ShakeSettings ReadSettings() {
    ShakeSettings out{};
    if (!g_registry || projectwmd::core_qol::IsOnlineSafeMode()) return out;

    const int count = g_registry->Count();
    const ModEntry* mod = nullptr;
    for (int i = 0; i < count; ++i) {
        const ModEntry* entry = g_registry->Get(i);
        if (entry && entry->id == "camera_shake") {
            mod = entry;
            break;
        }
    }
    if (!mod || !mod->enabled) {
        out.enabled = false;
        return out;
    }

    out.enabled = true;

    const std::string intensity = mod->GetSettingValue("intensity");
    if (intensity == "Subtle") {
        out.intensityMult = 0.20f;
    } else if (intensity == "Strong") {
        out.intensityMult = 1.00f;
    } else if (intensity == "Extreme") {
        out.intensityMult = 1.65f;
    } else {
        // Normal (default)
        out.intensityMult = 0.55f;
    }

    const std::string decay = mod->GetSettingValue("decay_speed");
    if (decay == "Slow") {
        out.decayRate = 0.45f;
    } else if (decay == "Snappy") {
        out.decayRate = 1.65f;
    } else {
        out.decayRate = 0.85f;
    }

    out.distanceFalloff = IsBoolEnabled(mod->GetSettingValue("distance_falloff"));
    out.incomingShake   = IsBoolEnabled(mod->GetSettingValue("incoming_shake"));

    const std::string manualHold = mod->GetSettingValue("manual_hold");
    if (manualHold == "5s") {
        out.manualHold = ManualHoldMode::Sec5;
    } else if (manualHold == "15s") {
        out.manualHold = ManualHoldMode::Sec15;
    } else if (manualHold == "Never") {
        out.manualHold = ManualHoldMode::Never;
    } else {
        out.manualHold = ManualHoldMode::Vanilla;
    }

    const std::string eventFilter = mod->GetSettingValue("event_filter");
    if (eventFilter == "Lowest") {
        out.minInterest = 4; // skip kInterest_Lowest (3)
    } else if (eventFilter == "Low") {
        out.minInterest = 5; // skip Lowest/VeryLow (3..4)
    } else if (eventFilter == "Medium") {
        out.minInterest = 6; // skip Lowest/VeryLow/Low (3..5)
    } else {
        out.minInterest = 3; // kInterest_Lowest (vanilla)
    }

    const std::string zoomOut = mod->GetSettingValue("zoom_out");
    if (zoomOut == "1.15x") {
        out.zoomOutMult = 1.15f;
    } else if (zoomOut == "1.3x") {
        out.zoomOutMult = 1.30f;
    } else if (zoomOut == "1.5x") {
        out.zoomOutMult = 1.50f;
    } else {
        out.zoomOutMult = 1.0f;
    }

    const std::string zoomIn = mod->GetSettingValue("zoom_in");
    if (zoomIn == "0.85x") {
        out.zoomInMult = 0.85f;
    } else if (zoomIn == "0.7x") {
        out.zoomInMult = 0.70f;
    } else if (zoomIn == "0.55x") {
        out.zoomInMult = 0.55f;
    } else {
        out.zoomInMult = 1.0f;
    }

    const std::string panSpeed = mod->GetSettingValue("pan_speed");
    if (panSpeed == "Slow") {
        out.trackSpeedMult = 0.55f;
    } else if (panSpeed == "Fast") {
        out.trackSpeedMult = 1.55f;
    } else if (panSpeed == "Snappy") {
        out.trackSpeedMult = 2.40f;
    } else {
        out.trackSpeedMult = 1.0f;
    }

    const std::string smoothing = mod->GetSettingValue("smoothing");
    if (smoothing == "Snappy") {
        out.smoothLerpMult = 1.75f;
    } else if (smoothing == "Smooth") {
        out.smoothLerpMult = 0.55f;
    } else if (smoothing == "Cinematic") {
        out.smoothLerpMult = 0.30f;
    } else {
        out.smoothLerpMult = 1.0f;
    }

    return out;
}

void ResetCameraControlCache() {
    g_lastCamPtr = nullptr;
    g_hasSavedMaxZ = false;
    g_savedVanillaMaxZ = 0.0f;
    g_lastAppliedMaxZ = 0.0f;
    g_hasSavedMinZ = false;
    g_savedVanillaMinZ = 0.0f;
    g_lastAppliedMinZ = 0.0f;
    g_hasSavedTrackSpeed = false;
    g_savedVanillaTrackSpeed = 0.0f;
    g_lastAppliedTrackSpeed = 0.0f;
    g_hasSavedLerp1 = false;
    g_savedVanillaLerp1 = 0.0f;
    g_lastAppliedLerp1 = 0.0f;
    g_hasSavedLerp2 = false;
    g_savedVanillaLerp2 = 0.0f;
    g_lastAppliedLerp2 = 0.0f;
}

void RestoreCameraControls(uint8_t* camBytes) {
    if (!camBytes) return;
    if (g_hasSavedMaxZ && g_savedVanillaMaxZ > 1.0f) {
        std::memcpy(camBytes + OFF_CAM_MAX_Z, &g_savedVanillaMaxZ, sizeof(float));
        g_lastAppliedMaxZ = g_savedVanillaMaxZ;
        camBytes[OFF_CAM_DIRTY_FLAG] = 1;
    }
    if (g_hasSavedMinZ && g_savedVanillaMinZ > 1.0f) {
        std::memcpy(camBytes + OFF_CAM_MIN_Z, &g_savedVanillaMinZ, sizeof(float));
        g_lastAppliedMinZ = g_savedVanillaMinZ;
        camBytes[OFF_CAM_DIRTY_FLAG] = 1;
    }
    if (g_hasSavedTrackSpeed && g_savedVanillaTrackSpeed > 0.0f) {
        std::memcpy(camBytes + OFF_CAM_TRACK_SPEED, &g_savedVanillaTrackSpeed, sizeof(float));
        g_lastAppliedTrackSpeed = g_savedVanillaTrackSpeed;
    }
    if (g_hasSavedLerp1 && g_savedVanillaLerp1 > 0.0f) {
        std::memcpy(camBytes + OFF_CAM_LERP_1, &g_savedVanillaLerp1, sizeof(float));
        g_lastAppliedLerp1 = g_savedVanillaLerp1;
    }
    if (g_hasSavedLerp2 && g_savedVanillaLerp2 > 0.0f) {
        std::memcpy(camBytes + OFF_CAM_LERP_2, &g_savedVanillaLerp2, sizeof(float));
        g_lastAppliedLerp2 = g_savedVanillaLerp2;
    }
}

void ApplyCameraControls(void* cam, uint8_t* camBytes, const ShakeSettings& cfg, float dt) {
    if (cam != g_lastCamPtr) {
        ResetCameraControlCache();
        g_lastCamPtr = cam;
    }

    // 1) Manual camera focus return (prevents forced auto-focus snap back while exploring)
    if (cfg.manualHold != ManualHoldMode::Vanilla) {
        int32_t trackMode = -1;
        std::memcpy(&trackMode, camBytes + OFF_CAM_TRACK_MODE, sizeof(int32_t));
        if (trackMode >= 0 && trackMode <= 2) {
            if (trackMode == 2) {
                float manualTimer = 0.0f;
                std::memcpy(&manualTimer, camBytes + OFF_CAM_MANUAL_TIMER, sizeof(float));
                if (std::isfinite(manualTimer) && manualTimer > 0.0f) {
                    if (cfg.manualHold == ManualHoldMode::Never) {
                        manualTimer = 0.0f;
                    } else if (cfg.manualHold == ManualHoldMode::Sec15) {
                        manualTimer = std::max(0.0f, manualTimer - dt * 0.80f);
                    } else if (cfg.manualHold == ManualHoldMode::Sec5) {
                        manualTimer = std::max(0.0f, manualTimer - dt * 0.50f);
                    }
                    std::memcpy(camBytes + OFF_CAM_MANUAL_TIMER, &manualTimer, sizeof(float));
                }
            }
        } else if (!g_loggedBadTrackMode && g_log) {
            g_loggedBadTrackMode = true;
            g_log("[Camera] Unexpected m_trackingMode=%d at +0x%X; skipping manual hold override",
                  trackMode, static_cast<unsigned>(OFF_CAM_TRACK_MODE));
        }
    }

    // 2) Expanded max zoom-out (reversible; preserves game updates when map changes)
    float curMaxZ = 0.0f;
    std::memcpy(&curMaxZ, camBytes + OFF_CAM_MAX_Z, sizeof(float));
    if (std::isfinite(curMaxZ) && curMaxZ > 1.0f) {
        if (!g_hasSavedMaxZ || std::fabs(curMaxZ - g_lastAppliedMaxZ) > 0.5f) {
            g_savedVanillaMaxZ = curMaxZ;
            g_hasSavedMaxZ = true;
        }
        const float targetMaxZ = g_savedVanillaMaxZ * cfg.zoomOutMult;
        if (std::fabs(curMaxZ - targetMaxZ) > 0.5f) {
            std::memcpy(camBytes + OFF_CAM_MAX_Z, &targetMaxZ, sizeof(float));
            g_lastAppliedMaxZ = targetMaxZ;
            camBytes[OFF_CAM_DIRTY_FLAG] = 1;
        } else {
            g_lastAppliedMaxZ = curMaxZ;
        }
    }

    // 2b) Closer min zoom-in (reversible; stays safely below maxZ)
    float curMinZ = 0.0f;
    std::memcpy(&curMinZ, camBytes + OFF_CAM_MIN_Z, sizeof(float));
    if (std::isfinite(curMinZ) && curMinZ > 1.0f) {
        if (!g_hasSavedMinZ || std::fabs(curMinZ - g_lastAppliedMinZ) > 0.5f) {
            g_savedVanillaMinZ = curMinZ;
            g_hasSavedMinZ = true;
        }
        float effectiveMaxZ = (g_hasSavedMaxZ ? g_lastAppliedMaxZ : curMaxZ);
        float targetMinZ = std::max(10.0f, g_savedVanillaMinZ * cfg.zoomInMult);
        if (std::isfinite(effectiveMaxZ) && effectiveMaxZ > 20.0f) {
            targetMinZ = std::min(targetMinZ, effectiveMaxZ - 10.0f);
        }
        if (std::fabs(curMinZ - targetMinZ) > 0.5f) {
            std::memcpy(camBytes + OFF_CAM_MIN_Z, &targetMinZ, sizeof(float));
            g_lastAppliedMinZ = targetMinZ;
            camBytes[OFF_CAM_DIRTY_FLAG] = 1;
        } else {
            g_lastAppliedMinZ = curMinZ;
        }
    }

    // 3) Camera tracking speed multiplier (reversible; preserves zoom-based speed recalculations)
    float curSpeed = 0.0f;
    std::memcpy(&curSpeed, camBytes + OFF_CAM_TRACK_SPEED, sizeof(float));
    if (std::isfinite(curSpeed) && curSpeed > 0.01f && curSpeed < 100000.0f) {
        if (!g_hasSavedTrackSpeed || std::fabs(curSpeed - g_lastAppliedTrackSpeed) > 0.5f) {
            g_savedVanillaTrackSpeed = curSpeed;
            g_hasSavedTrackSpeed = true;
        }
        const float targetSpeed = g_savedVanillaTrackSpeed * cfg.trackSpeedMult;
        if (std::fabs(curSpeed - targetSpeed) > 0.5f) {
            std::memcpy(camBytes + OFF_CAM_TRACK_SPEED, &targetSpeed, sizeof(float));
            g_lastAppliedTrackSpeed = targetSpeed;
        } else {
            g_lastAppliedTrackSpeed = curSpeed;
        }
    }

    // 4) Tracking lerp smoothing (reversible; lower = smoother glide, higher = snappier)
    auto applyLerp = [&](size_t offset, bool& hasSaved, float& savedVal, float& lastApplied) {
        float curVal = 0.0f;
        std::memcpy(&curVal, camBytes + offset, sizeof(float));
        if (std::isfinite(curVal) && curVal > 0.0001f && curVal <= 1.0f) {
            if (!hasSaved || std::fabs(curVal - lastApplied) > 0.002f) {
                savedVal = curVal;
                hasSaved = true;
            }
            const float targetVal = std::clamp(savedVal * cfg.smoothLerpMult, 0.01f, 1.0f);
            if (std::fabs(curVal - targetVal) > 0.002f) {
                std::memcpy(camBytes + offset, &targetVal, sizeof(float));
                lastApplied = targetVal;
            } else {
                lastApplied = curVal;
            }
        }
    };
    applyLerp(OFF_CAM_LERP_1, g_hasSavedLerp1, g_savedVanillaLerp1, g_lastAppliedLerp1);
    applyLerp(OFF_CAM_LERP_2, g_hasSavedLerp2, g_savedVanillaLerp2, g_lastAppliedLerp2);
}

IncomingSlot* FindIncomingSlot(void* payload) {
    for (int i = 0; i < kMaxIncomingSlots; ++i) {
        if (g_incomingSlots[i].payload == payload) {
            return &g_incomingSlots[i];
        }
    }
    return nullptr;
}

IncomingSlot* AllocIncomingSlot(void* payload) {
    if (IncomingSlot* existing = FindIncomingSlot(payload)) {
        return existing;
    }
    int oldestIdx = 0;
    uint32_t oldestFrame = UINT32_MAX;
    for (int i = 0; i < kMaxIncomingSlots; ++i) {
        if (g_incomingSlots[i].payload == nullptr) {
            g_incomingSlots[i] = IncomingSlot{};
            g_incomingSlots[i].payload = payload;
            return &g_incomingSlots[i];
        }
        if (g_incomingSlots[i].lastSeenFrame < oldestFrame) {
            oldestFrame = g_incomingSlots[i].lastSeenFrame;
            oldestIdx = i;
        }
    }
    g_incomingSlots[oldestIdx] = IncomingSlot{};
    g_incomingSlots[oldestIdx].payload = payload;
    return &g_incomingSlots[oldestIdx];
}

void ClearIncomingSlots() {
    for (int i = 0; i < kMaxIncomingSlots; ++i) {
        g_incomingSlots[i] = IncomingSlot{};
    }
}

void OnExplosionTriggered(const void* explDesc) {
    if (!explDesc) return;

    const auto* base = static_cast<const uint8_t*>(explDesc);
    float posX = 0.0f;
    float posY = 0.0f;
    float gougeRadius = 0.0f;
    float shockRangeMax = 0.0f;
    float shockDamageMax = 0.0f;
    float pushForceMax = 0.0f;

    std::memcpy(&posX,           base + OFF_EXPL_POS_X,            sizeof(float));
    std::memcpy(&posY,           base + OFF_EXPL_POS_Y,            sizeof(float));
    std::memcpy(&gougeRadius,    base + OFF_EXPL_LAND_GOUGE_RAD,   sizeof(float));
    std::memcpy(&shockRangeMax,  base + OFF_EXPL_SHOCK_RANGE_MAX,  sizeof(float));
    std::memcpy(&shockDamageMax, base + OFF_EXPL_SHOCK_DAMAGE_MAX, sizeof(float));
    std::memcpy(&pushForceMax,   base + OFF_EXPL_PUSH_FORCE_MAX,   sizeof(float));

    const float worldX = posX;
    const float worldY = -posY;
    const float effectiveRadius = std::max(gougeRadius, shockRangeMax * 0.65f);
    if (effectiveRadius <= 1.0f && shockDamageMax <= 0.5f && pushForceMax <= 0.5f) {
        return;
    }

    lua_runtime::DispatchExplosion(worldX, worldY, effectiveRadius, shockDamageMax, pushForceMax);
    visual_remaster::NotifyExplosion(worldX, worldY, effectiveRadius, shockDamageMax, pushForceMax);

    const ShakeSettings cfg = ReadSettings();
    if (!cfg.enabled) return;

    const float radiusTerm = std::clamp(effectiveRadius / 250.0f, 0.0f, 1.25f);
    const float damageTerm = std::clamp(shockDamageMax / 65.0f, 0.0f, 1.25f);
    const float baseTrauma = std::clamp(0.55f * radiusTerm + 0.45f * damageTerm, 0.35f, 1.0f);

    float dirX = 0.0f;
    float dirY = 0.0f;
    const float distFactor = ComputeDistanceFactor(worldX, worldY, cfg.distanceFalloff, &dirX, &dirY);

    const float addedTrauma = baseTrauma * distFactor;

    // True additive stacking: Armageddon / Air Strike / Cluster meteors continuously build
    // trauma up to 1.35 without ever pausing or resetting the shake phase!
    if (g_trauma > 0.65f) {
        g_trauma = std::min(1.35f, g_trauma + addedTrauma * 0.50f);
    } else {
        g_trauma = std::min(1.35f, g_trauma + addedTrauma);
    }

    const float kickMag = std::clamp(addedTrauma * 28.0f * cfg.intensityMult, 0.0f, 65.0f);
    g_kickX = std::clamp(g_kickX + dirX * kickMag * (0.65f + 0.35f * FastRandSigned()), -75.0f, 75.0f);
    g_kickY = std::clamp(g_kickY + dirY * kickMag * (0.65f + 0.35f * FastRandSigned()), -75.0f, 75.0f);

    ++g_explosionCount;
    if (g_log && g_explosionCount <= 10) {
        g_log("[CameraShake] Explosion #%u pos=(%.1f, %.1f) rad=%.1f dmg=%.1f distF=%.2f mult=%.2f -> trauma=%.2f",
              g_explosionCount, worldX, worldY, effectiveRadius, shockDamageMax, distFactor, cfg.intensityMult, g_trauma);
    }
}

void* __fastcall Hook_ExplosionDesc_Copy(void* dst, void* edx, const void* src) {
    auto orig = reinterpret_cast<OrigExplosionCopyFn>(ADDR_EXPLOSION_COPY_ORIG);
    void* ret = orig(dst, edx, src);
    OnExplosionTriggered(src);
    return ret;
}

float __stdcall Hook_MissileBasePayload_Update(void* payload, float dt) {
    const ShakeSettings cfg = ReadSettings();
    bool whistleHint = false;
    const char* dropSoundName = nullptr;

    if (payload && cfg.enabled && cfg.incomingShake) {
        const auto* bytes = static_cast<const uint8_t*>(payload);
        uint32_t flags = 0;
        std::memcpy(&flags, bytes + OFF_PAYLOAD_FLAGS, sizeof(uint32_t));
        const bool isActive = ((flags & 1u) != 0u) && ((flags & 2u) == 0u);

        if (isActive && bytes[OFF_PAYLOAD_DROPSOUND_FLAG] != 0) {
            const char* soundPtr = nullptr;
            std::memcpy(&soundPtr, bytes + OFF_PAYLOAD_DROPSOUND_NAME, sizeof(const char*));
            if (soundPtr && soundPtr[0] != '\0') {
                dropSoundName = soundPtr;
                if (ContainsAsciiInsensitive(soundPtr, "whistle") ||
                    ContainsAsciiInsensitive(soundPtr, "drop") ||
                    ContainsAsciiInsensitive(soundPtr, "fall")) {
                    whistleHint = true;
                }
            }
        }
    }

    auto orig = reinterpret_cast<OrigBasePayloadUpdateFn>(ADDR_BASEPAYLOAD_UPDATE_ORIG);
    const float ret = orig(payload, dt);

    if (!payload || !cfg.enabled || !cfg.incomingShake) {
        return ret;
    }

    const auto* bytes = static_cast<const uint8_t*>(payload);
    uint32_t flags = 0;
    std::memcpy(&flags, bytes + OFF_PAYLOAD_FLAGS, sizeof(uint32_t));
    const bool isActive = ((flags & 1u) != 0u) && ((flags & 2u) == 0u);

    if (!isActive) {
        if (IncomingSlot* slot = FindIncomingSlot(payload)) {
            *slot = IncomingSlot{};
        }
        return ret;
    }

    float physX = 0.0f, physY = 0.0f, velX = 0.0f, velY = 0.0f;
    std::memcpy(&physX, bytes + OFF_PAYLOAD_POS_X, sizeof(float));
    std::memcpy(&physY, bytes + OFF_PAYLOAD_POS_Y, sizeof(float));
    std::memcpy(&velX,  bytes + OFF_PAYLOAD_VEL_X, sizeof(float));
    std::memcpy(&velY,  bytes + OFF_PAYLOAD_VEL_Y, sizeof(float));

    const float worldX = physX;
    const float worldY = -physY;

    const bool isPlungingFast = (velY > 24.0f) || (whistleHint && velY > 8.0f);
    const float stepDt = (std::isfinite(dt) && dt > 0.0f && dt < 0.1f) ? dt : 0.016f;

    if (isPlungingFast) {
        IncomingSlot* slot = AllocIncomingSlot(payload);
        const bool wasNew = (slot->lastSeenFrame == 0);
        slot->fallTime += stepDt;
        slot->worldX = worldX;
        slot->worldY = worldY;
        slot->downSpeed = velY;
        if (whistleHint) slot->whistleHint = true;
        slot->lastSeenFrame = g_frameCounter;

        if (wasNew && g_log && g_incomingCount < 10) {
            ++g_incomingCount;
            g_log("[CameraShake] Plunging #%u sound='%s' pos=(%.1f, %.1f) vel=(%.1f, %.1f)",
                  g_incomingCount, dropSoundName ? dropSoundName : "", worldX, worldY, velX, velY);
        }
    } else if (IncomingSlot* slot = FindIncomingSlot(payload)) {
        if (velY < 10.0f) {
            *slot = IncomingSlot{};
        }
    }

    return ret;
}

float EvaluateIncomingRumble(const ShakeSettings& cfg) {
    if (!cfg.incomingShake) {
        ClearIncomingSlots();
        return 0.0f;
    }

    float maxRumble = 0.0f;
    int activeCount = 0;

    for (int i = 0; i < kMaxIncomingSlots; ++i) {
        IncomingSlot& slot = g_incomingSlots[i];
        if (!slot.payload) continue;

        if (g_frameCounter > slot.lastSeenFrame + 2u) {
            slot = IncomingSlot{};
            continue;
        }

        const float minFallTime = slot.whistleHint ? 0.0f : 0.22f;
        if (slot.fallTime < minFallTime) {
            continue;
        }

        const float activeTime = slot.fallTime - minFallTime;
        const float timeRamp   = std::clamp(0.18f + (activeTime / 1.10f) * 0.82f, 0.18f, 1.0f);
        const float speedTerm  = std::clamp((slot.downSpeed - 18.0f) / 38.0f, 0.25f, 1.15f);
        const float distFactor = ComputeDistanceFactor(slot.worldX, slot.worldY, cfg.distanceFalloff);

        const float rumble = std::clamp(timeRamp * speedTerm * distFactor, 0.0f, 1.0f);
        if (rumble > maxRumble) {
            maxRumble = rumble;
        }
        ++activeCount;
    }

    if (activeCount > 1) {
        const float barrageBonus = std::min(0.30f, static_cast<float>(activeCount - 1) * 0.08f);
        maxRumble = std::min(1.0f, maxRumble + barrageBonus);
    }

    if (g_omgLastTick != 0 && g_frameCounter <= g_omgLastTick + 3u) {
        maxRumble = std::max(maxRumble, g_omgRumble);
    } else if (g_omgLastTick != 0) {
        g_omgRumble = 0.0f;
        g_omgLastTick = 0;
    }

    return maxRumble;
}

void __fastcall Hook_LaserStrike_Charge(void* gadget, void* edx, void* timeCtx) {
    const auto& a = projectwmd::addr::Get();
    auto orig = reinterpret_cast<OrigLaserStateFn>(a.fn_laser_charge_orig);
    if (orig) orig(gadget, edx, timeCtx);

    if (!gadget || !timeCtx) return;
    float now = 0.0f, start = 0.0f, dur = 0.0f;
    std::memcpy(&now,   static_cast<const uint8_t*>(timeCtx) + 0x04,  sizeof(float));
    std::memcpy(&start, static_cast<const uint8_t*>(gadget)  + 0x300, sizeof(float));
    std::memcpy(&dur,   static_cast<const uint8_t*>(gadget)  + 0x30C, sizeof(float));

    const float p = std::clamp((now - start) / std::max(0.05f, dur), 0.0f, 1.0f);
    if (p < 0.85f) {
        // Progressive charge rumble ramping up with the rising sound
        const float norm = p / 0.85f;
        g_omgRumble = 0.08f + 0.72f * std::pow(norm, 1.35f);
    } else {
        // Brief dramatic silence/pause right before the orbital beam fires
        g_omgRumble = 0.0f;
    }
    g_omgLastTick = g_frameCounter;
}

void __fastcall Hook_LaserStrike_Fire(void* gadget, void* edx, void* timeCtx) {
    const auto& a = projectwmd::addr::Get();
    auto orig = reinterpret_cast<OrigLaserStateFn>(a.fn_laser_fire_orig);
    if (orig) orig(gadget, edx, timeCtx);

    if (!gadget) return;
    // Heavy sustained shake + trauma while the OMG beam is firing
    g_omgRumble = 1.0f;
    g_omgLastTick = g_frameCounter;
    g_trauma = std::max(g_trauma, 0.88f);
}

void* __fastcall Hook_ActivityMan_GetTrackable(
    void* activityMan, void* edx, int32_t minInterest, int32_t* outCount, int32_t maxInterest)
{
    auto orig = reinterpret_cast<OrigGetTrackableFn>(ADDR_CAM_GET_TRACKABLE_ORIG);
    if (!orig) {
        if (outCount) *outCount = 0;
        return nullptr;
    }

    const ShakeSettings cfg = ReadSettings();
    if (cfg.enabled && cfg.minInterest > 3 && minInterest < cfg.minInterest) {
        if (maxInterest < cfg.minInterest) {
            if (outCount) *outCount = 0;
            // Call orig with kInterest_Num (13) so we always return ActivityMan's valid buffer pointer.
            return orig(activityMan, edx, 13, outCount, 13);
        }
        minInterest = cfg.minInterest;
    }
    return orig(activityMan, edx, minInterest, outCount, maxInterest);
}

void __fastcall Hook_CameraMan_UpdateShake(void* cam, void* edx) {
    ++g_frameCounter;

    const ShakeSettings cfg = ReadSettings();

    // Suppress vanilla's resetting cosine shake so rapid explosions (Armageddon) stack smoothly
    if (cam && cfg.enabled) {
        auto* camBytes = static_cast<uint8_t*>(cam);
        int32_t zeroState = 0;
        std::memcpy(camBytes + OFF_CAM_SHAKE_STATE, &zeroState, sizeof(int32_t));
    }

    auto orig = reinterpret_cast<OrigUpdateShakeFn>(ADDR_CAM_UPDATESHAKE_ORIG);
    orig(cam, edx);

    if (!cam) return;

    auto* camBytes = static_cast<uint8_t*>(cam);

    if (!cfg.enabled) {
        if (g_wasShaking || g_trauma > 0.0f || g_incomingRumble > 0.0f) {
            Reset();
            camBytes[OFF_CAM_DIRTY_FLAG] = 1;
        }
        if (g_hasSavedMaxZ || g_hasSavedMinZ || g_hasSavedTrackSpeed || g_hasSavedLerp1 || g_hasSavedLerp2) {
            RestoreCameraControls(camBytes);
            ResetCameraControlCache();
        }
        return;
    }

    float dt = *reinterpret_cast<const float*>(ADDR_FRAME_DT);
    if (!std::isfinite(dt) || dt < 0.0f) dt = 0.0f;
    if (dt > 0.1f) dt = 0.1f;

    ApplyCameraControls(cam, camBytes, cfg, dt);

    const float targetIncoming = EvaluateIncomingRumble(cfg);
    const float incomingRate = (targetIncoming > g_incomingRumble) ? 9.0f : 16.0f;
    g_incomingRumble += (targetIncoming - g_incomingRumble) * std::min(1.0f, incomingRate * dt);
    if (targetIncoming == 0.0f && g_incomingRumble < 0.005f) {
        g_incomingRumble = 0.0f;
    }

    const bool hasExplosion = (g_trauma > 0.002f || std::fabs(g_kickX) > 0.1f || std::fabs(g_kickY) > 0.1f);
    const bool hasIncoming  = (g_incomingRumble > 0.005f);

    if (!hasExplosion && !hasIncoming) {
        if (g_wasShaking) {
            g_trauma = 0.0f;
            g_incomingRumble = 0.0f;
            g_kickX = 0.0f;
            g_kickY = 0.0f;
            g_wasShaking = false;
            camBytes[OFF_CAM_DIRTY_FLAG] = 1;
        }
        return;
    }

    g_trauma = std::max(0.0f, g_trauma - cfg.decayRate * dt);
    const float explShake = std::pow(g_trauma, 1.30f);

    const float kickDecay = std::exp(-10.0f * dt);
    g_kickX *= kickDecay;
    g_kickY *= kickDecay;

    g_shakeTime += dt;
    const float t = g_shakeTime;

    float zoomScale = 1.0f;
    float camZ = 0.0f, minZ = 0.0f, maxZ = 0.0f;
    std::memcpy(&camZ, camBytes + OFF_CAM_EYE_Z, sizeof(float));
    std::memcpy(&minZ, camBytes + OFF_CAM_MIN_Z, sizeof(float));
    std::memcpy(&maxZ, camBytes + OFF_CAM_MAX_Z, sizeof(float));
    if (std::isfinite(camZ) && std::isfinite(minZ) && std::isfinite(maxZ) && (maxZ - minZ) > 1.0f) {
        const float zNorm = std::clamp((camZ - minZ) / (maxZ - minZ), 0.0f, 1.0f);
        zoomScale = 0.85f + 0.55f * zNorm;
    }

    float offsetX = 0.0f;
    float offsetY = 0.0f;
    float offsetZ = 0.0f;

    // 1) Explosion shake (render-only offset + Z zoom-punch around LIVE real camera)
    if (hasExplosion) {
        const float oscX = 0.55f * std::sin(t * 45.0f) + 0.30f * std::cos(t * 73.3f) + 0.15f * FastRandSigned();
        const float oscY = 0.55f * std::cos(t * 51.7f) + 0.30f * std::sin(t * 85.1f) + 0.15f * FastRandSigned();
        constexpr float kMaxExplUnits = 100.0f;
        const float amp = kMaxExplUnits * cfg.intensityMult * zoomScale * explShake;
        offsetX += oscX * amp + g_kickX;
        offsetY += oscY * amp + g_kickY;

        // Momentary Z-axis zoom-punch on impact (scales cleanly with intensity)
        constexpr float kMaxZoomPunch = 60.0f;
        offsetZ = -kMaxZoomPunch * cfg.intensityMult * zoomScale * explShake;
    }

    // 2) Dynamic incoming-projectile rumble (escalating high-frequency tension vibration)
    if (hasIncoming) {
        const float rumbleCurve = std::pow(g_incomingRumble, 1.35f);
        const float rumX = 0.45f * std::sin(t * 69.0f) + 0.35f * std::cos(t * 111.3f) + 0.20f * FastRandSigned();
        const float rumY = 0.45f * std::cos(t * 75.7f) + 0.35f * std::sin(t * 119.9f) + 0.20f * FastRandSigned();
        constexpr float kMaxIncomingUnits = 32.0f;
        const float rumAmp = kMaxIncomingUnits * cfg.intensityMult * zoomScale * rumbleCurve;
        offsetX += rumX * rumAmp;
        offsetY += rumY * rumAmp;
    }

    offsetX = std::clamp(offsetX, -320.0f, 320.0f);
    offsetY = std::clamp(offsetY, -320.0f, 320.0f);
    offsetZ = std::clamp(offsetZ, -220.0f, 0.0f);

    std::memcpy(camBytes + OFF_CAM_SHAKE_OFF_X, &offsetX, sizeof(float));
    std::memcpy(camBytes + OFF_CAM_SHAKE_OFF_Y, &offsetY, sizeof(float));
    std::memcpy(camBytes + OFF_CAM_SHAKE_OFF_Z, &offsetZ, sizeof(float));

    camBytes[OFF_CAM_DIRTY_FLAG] = 1;
    g_wasShaking = true;
}

} // namespace

void Init(const ModRegistry* registry, LogFn logFn) {
    g_registry = registry;
    g_log = logFn;
    Reset();
}

void Reset() {
    g_trauma = 0.0f;
    g_incomingRumble = 0.0f;
    g_shakeTime = 0.0f;
    g_kickX = 0.0f;
    g_kickY = 0.0f;
    g_wasShaking = false;
    g_omgRumble = 0.0f;
    g_omgLastTick = 0;
    g_loggedBadTrackMode = false;
    ResetCameraControlCache();
    ClearIncomingSlots();
}

bool InstallHooks(PatchCallSiteFn patchCallSite, PatchVtableEntryFn patchVtableEntry) {
    if (!patchCallSite) return false;

    const bool okExpl = patchCallSite(
        ADDR_EXPLOSION_COPY_CALLSITE,
        nullptr,
        reinterpret_cast<void*>(&Hook_ExplosionDesc_Copy));
    const bool okCam = patchCallSite(
        ADDR_CAM_UPDATESHAKE_CALLSITE,
        nullptr,
        reinterpret_cast<void*>(&Hook_CameraMan_UpdateShake));
    const bool okTrackable = (ADDR_CAM_GET_TRACKABLE_CS && ADDR_CAM_GET_TRACKABLE_ORIG)
        ? patchCallSite(
              ADDR_CAM_GET_TRACKABLE_CS,
              nullptr,
              reinterpret_cast<void*>(&Hook_ActivityMan_GetTrackable))
        : false;
    const bool okIncoming = patchCallSite(
        ADDR_MISSILE_BASEUPD_CALLSITE,
        nullptr,
        reinterpret_cast<void*>(&Hook_MissileBasePayload_Update));

    const auto& a = projectwmd::addr::Get();
    const bool okOmgCharge = (patchVtableEntry && a.vt_laser_charge && a.fn_laser_charge_orig)
        ? patchVtableEntry(a.vt_laser_charge, a.fn_laser_charge_orig, reinterpret_cast<void*>(&Hook_LaserStrike_Charge))
        : false;
    const bool okOmgFire = (patchVtableEntry && a.vt_laser_fire && a.fn_laser_fire_orig)
        ? patchVtableEntry(a.vt_laser_fire, a.fn_laser_fire_orig, reinterpret_cast<void*>(&Hook_LaserStrike_Fire))
        : false;

    if (g_log) {
        g_log("[CameraShake] Hooks installed: Explosion=%d CameraShake=%d Trackable=%d Incoming=%d OmgFX=%d/%d",
              okExpl, okCam, okTrackable, okIncoming, okOmgCharge, okOmgFire);
    }
    return okExpl && okCam && okIncoming;
}

void AddExternalTrauma(float amount) {
    if (amount <= 0.0f) return;
    g_trauma = std::min(1.35f, g_trauma + std::clamp(amount, 0.0f, 1.35f));
}

float GetCurrentTrauma() {
    return g_trauma;
}

} // namespace camera_shake
} // namespace projectwmd
