#include "modules/smart_ai/smart_ai.h"
#include "core/addresses.h"
#include "core/core_qol.h"
#include "core/mod_registry.h"
#include "modules/wild_modes/wild_modes.h"

#include <windows.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>

namespace projectwmd::smart_ai {

namespace {

const ModRegistry* g_mods = nullptr;
LogFn              g_log  = nullptr;

// Live engine pointers captured from ParseCpuCharacter calls
void* g_aiShotMan = nullptr;
void* g_aiNodeMan = nullptr;

// Pristine vanilla CpuCharacter per-field float snapshots (NEVER memcpy whole structs!)
constexpr int    kNumDiffs            = 5;
constexpr size_t kShotProfileStride   = 0x0154;
constexpr size_t kNodeProfileStride   = 0x00E8;

struct ShotFieldSnapshot {
    float wormDied;
    float vehDestroyed;
    float friendlyPen;
    float closeVehBonus;
    float closeCurPen;
    float dangerPen;
    float maxTestSec;
    float err[8];       // 0xE5C..0xE78
    float minScoreRng;  // 0xE7C
    float maxScoreRng;  // 0xE80
    float maxGunErr;    // 0xE84
    float craftChance;  // 0xEB0
    float dismChance;   // 0xEB4
};

struct NodeFieldSnapshot {
    float vehSafeBonus; // 0x4B39C
    float moveSec;      // 0x4B3D4
    float crateSec;     // 0x4B3D8
    float shotSec;      // 0x4B3DC
    float maxFlyStart;  // 0x4B3E0
    float maxFlyLand;   // 0x4B3E4
};

bool g_hasShotSnapshot = false;
bool g_hasNodeSnapshot = false;
ShotFieldSnapshot g_vanillaShot[kNumDiffs]{};
NodeFieldSnapshot g_vanillaNode[kNumDiffs]{};

// TeamData inspection helpers (GOG stride 0x698, Steam stride 0x6AC)
constexpr size_t kDefaultTeamDataBytes = 0x698;
constexpr size_t kMaxTeamDataBytes     = 0x1000;
constexpr int    kMaxTeams             = 6;
constexpr int    kEquipCount           = 0x84;
constexpr size_t OFF_TM_TEAMDATA       = 0x6C;
constexpr size_t OFF_TD_WORM_CNT       = 0x04;
constexpr size_t OFF_TD_ALIVE_ARR      = 0xC8;
constexpr size_t OFF_TD_SURRENDER      = 0x15C;
constexpr size_t OFF_TD_AMMO_ARR       = 0x15D;
constexpr size_t OFF_TD_DELAY_ARR      = 0x1E1;

// Key weapon IDs (verified directly from g_EquipTable 0x011E6160)
constexpr int WEP_BAZOOKA       = 0;
constexpr int WEP_GRENADE       = 1;
constexpr int WEP_CLUSTER_BOMB  = 2;
constexpr int WEP_BANANA_BOMB   = 3;
constexpr int WEP_HOLY_HAND     = 4;
constexpr int WEP_SHOTGUN       = 5;
constexpr int WEP_UZI           = 6;
constexpr int WEP_JETPACK       = 7;
constexpr int WEP_PARACHUTE     = 8;
constexpr int WEP_SENTRY_GUN    = 9;
constexpr int WEP_FIRE_PUNCH    = 10;
constexpr int WEP_BASEBALL_BAT  = 11;
constexpr int WEP_PROD          = 12;
constexpr int WEP_ELECTROMAGNET = 13;
constexpr int WEP_GIRDER        = 14;
constexpr int WEP_DYNAMITE      = 15;
constexpr int WEP_MINE          = 16;
constexpr int WEP_SHEEP         = 17;
constexpr int WEP_SUPER_SHEEP   = 18;
constexpr int WEP_OLD_LADY      = 19;
constexpr int WEP_AIR_STRIKE    = 20;
constexpr int WEP_BUNKER_BUSTER = 21;
constexpr int WEP_HOMING        = 22;
constexpr int WEP_CONCRETE_DONK = 23;
constexpr int WEP_ARMAGEDDON    = 24;
constexpr int WEP_NINJA_ROPE    = 25;
constexpr int WEP_BLOWTORCH     = 26;
constexpr int WEP_TELEPORT      = 27;
constexpr int WEP_WORM_SELECT   = 28;
constexpr int WEP_SKIP_GO       = 29;
constexpr int WEP_SHEEP_ROPE    = 30;
constexpr int WEP_CARPET_BOMB   = 31;
constexpr int WEP_DODGY_PHONE   = 32;
constexpr int WEP_UNWANTED_PRES = 33;
constexpr int WEP_OMG_STRIKE    = 34;
constexpr int WEP_DRONE           = 35;
constexpr int WEP_W1_ROCKET       = 36;
constexpr int WEP_FLAMETHROWER    = 44;
constexpr int WEP_FURIOUS_PROD    = 55;
constexpr int WEP_COMBAT_CHUTE    = 56;
constexpr int WEP_WORM_SEL_ADV    = 62;
constexpr int WEP_JETPACK_DROP    = 63;
constexpr int WEP_MEGA_PUNCH      = 64;
constexpr int WEP_FULL_BLOWTORCH  = 65;
constexpr int WEP_ALLOY_BAT       = 66;
constexpr int WEP_DEMON_STRIKE    = 68;
constexpr int WEP_HOMING_CLUSTILE = 71;
constexpr int WEP_ANGRY_DONKEY    = 72;
constexpr int WEP_TRIPLE_BUNKER   = 74;
constexpr int WEP_STINK_CARPET    = 75;
constexpr int WEP_ROPE_PRO        = 77;
constexpr int WEP_SAFE_TELEPORT   = 84;
constexpr int WEP_OMGLOL_STRIKE   = 88;
constexpr int WEP_MINE_STRIKE     = 90;
constexpr int WEP_DOUBLE_PROD     = 91;
constexpr int WEP_BALLOON         = 93;
constexpr int WEP_ROPE_EASY       = 96;
constexpr int WEP_FLAMING_BAT     = 98;
constexpr int WEP_MEGA_BUNKER     = 100;
constexpr int WEP_TUNNEL_KIT      = 103;
constexpr int WEP_GIRDER_GIRTH    = 104;
constexpr int WEP_FREEDOM_STRIKE  = 113;
constexpr int WEP_MAGNETIC_DRONE  = 119;
constexpr int WEP_VEHICLE_START   = 120; // 120..131 = TankGun, HeliGun, MechSlam, Static turrets

struct SmartAiSettings {
    bool enabled           = true;
    int  fastSteps         = 12;   // 1=Off, 12=Fast, 24=Instant
    bool smartAim          = true;
    bool smartVehicles     = true;
    bool smartCrafting     = true;
    bool adaptiveTactics   = true;
    bool adaptiveInventory = true;
    bool noSkipFallback    = true;
};

// Adaptive Opponent & Battlefield Analyzer state
struct TeamTelemetry {
    int     aliveWorms          = 0;
    int     totalDismantles     = 0;
    int     lastDismantledEquip = -1;
    bool    hasPrevAmmo         = false;
    bool    transientArsenal    = false;
    bool    scarceArsenal       = false;
    int     consecutiveSkips    = 0;
    uint8_t prevAmmo[WEP_VEHICLE_START]{};
};

struct AdaptiveState {
    void* lastTeamMan        = nullptr;
    int   turnCounter        = 0;
    int   quietTurns         = 0; // consecutive turns with 0 worm deaths (camper indicator)
    int   rapidKillTurns     = 0; // turns with sudden multi-worm / burst kills (aggressive/water-hunter)
    int   prevTotalAlive     = -1;
    int   leadingTeam        = -1;
    bool  enemyCamper        = false;
    bool  enemyAggressive    = false;
    bool  loggedStyle        = false;
    TeamTelemetry teams[kMaxTeams]{};
};

AdaptiveState g_adapt{};
uint32_t      g_tickCounter     = 0;
uint32_t      g_pickerTurn      = 0;
uint32_t      g_equipCountOff   = 0xD68;
uint32_t      g_equipEntriesOff = 0x948;

bool IsBoolOn(const std::string& v) {
    return v != "false" && v != "FALSE" && v != "OFF" && v != "Off" && v != "off" && v != "0";
}

SmartAiSettings ReadSettings() {
    SmartAiSettings s{};
    if (!g_mods || projectwmd::core_qol::IsOnlineSafeMode()) return s;
    const int n = g_mods->Count();
    for (int i = 0; i < n; ++i) {
        const ModEntry* e = g_mods->Get(i);
        if (!e || e->id != "smart_ai") continue;
        s.enabled = e->enabled;
        const std::string ft = e->GetSettingValue("fast_thinking");
        if (ft == "Instant")  s.fastSteps = 24;
        else if (ft == "Off") s.fastSteps = 1;
        else                  s.fastSteps = 12;
        s.smartAim        = IsBoolOn(e->GetSettingValue("smart_aim"));
        s.smartVehicles   = IsBoolOn(e->GetSettingValue("smart_vehicles"));
        s.smartCrafting     = IsBoolOn(e->GetSettingValue("smart_crafting"));
        s.adaptiveTactics   = IsBoolOn(e->GetSettingValue("adaptive_tactics"));
        s.adaptiveInventory = IsBoolOn(e->GetSettingValue("adaptive_inventory"));
        s.noSkipFallback    = IsBoolOn(e->GetSettingValue("no_skip_fallback"));
        break;
    }
    return s;
}

size_t GetTeamDataStride() {
    static size_t s_stride = 0;
    if (s_stride != 0) return s_stride;
    s_stride = kDefaultTeamDataBytes;
    const uintptr_t fn = projectwmd::addr::Get().fn_read_teamdata;
    if (fn) {
        const auto* p = reinterpret_cast<const uint8_t*>(fn);
        for (size_t i = 0x30; i + 5 <= 0xE0; ++i) {
            if (p[i] == 0x68) {
                uint32_t imm = 0;
                std::memcpy(&imm, p + i + 1, sizeof(uint32_t));
                if (imm >= 0x600 && imm <= kMaxTeamDataBytes && (imm % 4u) == 0u) {
                    s_stride = imm;
                    break;
                }
            }
        }
    }
    return s_stride;
}

bool ReadTeamDataDecrypted(void* teamMan, int teamIdx, uint8_t* outBuf, size_t stride) {
    const auto& a = projectwmd::addr::Get();
    if (!teamMan || !a.g_xor_key || teamIdx < 0 || teamIdx >= kMaxTeams) return false;
    const uint32_t key = *reinterpret_cast<const uint32_t*>(a.g_xor_key);
    const auto* src = reinterpret_cast<const uint8_t*>(teamMan) + OFF_TM_TEAMDATA + static_cast<size_t>(teamIdx) * stride;
    std::memcpy(outBuf, src, stride);
    auto* dwords = reinterpret_cast<uint32_t*>(outBuf);
    const size_t dwordsCnt = stride / 4;
    for (size_t i = 0; i < dwordsCnt; ++i) {
        dwords[i] ^= key;
    }
    return true;
}

int CountAliveWorms(const uint8_t* td) {
    if (td[OFF_TD_SURRENDER] != 0u) return 0;
    int32_t cnt = 0;
    std::memcpy(&cnt, td + OFF_TD_WORM_CNT, sizeof(int32_t));
    if (cnt <= 0 || cnt > 8) return 0;
    int alive = 0;
    for (int i = 0; i < cnt; ++i) {
        if (td[OFF_TD_ALIVE_ARR + static_cast<size_t>(i)] != 0u) ++alive;
    }
    return alive;
}

inline float& AtF(void* obj, size_t off) {
    return *reinterpret_cast<float*>(static_cast<uint8_t*>(obj) + off);
}

// Re-apply Smart AI + AdaptiveBrain tuning cleanly to ONLY our verified float fields.
// When Smart AI is OFF, restores 100% exact vanilla float values immediately.
void SyncAiProfiles() {
    const SmartAiSettings s = ReadSettings();

    // Difficulty-scaled multipliers: {VeryEasy, Easy, Normal, Hard, Insane}
    // Keep Insane aim sharp (0.25x error) but human — avoids absurd cross-map sky-bazooka snipes
    // while preferring nearby targets over distant low-risk shots.
    static constexpr float kAimErrScale[kNumDiffs]   = { 1.00f, 0.85f, 0.65f, 0.40f, 0.25f };
    static constexpr float kKillMult[kNumDiffs]      = { 1.05f, 1.15f, 1.40f, 2.00f, 2.50f };
    static constexpr float kMinScoreRng[kNumDiffs]   = { 0.00f, 0.35f, 0.62f, 0.78f, 0.86f };
    static constexpr float kCraftChance[kNumDiffs]   = { 0.10f, 0.25f, 0.45f, 0.70f, 0.85f };

    const float adaptCoverMult  = (s.adaptiveTactics && g_adapt.enemyAggressive) ? 1.45f : 1.0f;
    const float adaptKillBonus  = (s.adaptiveTactics && g_adapt.leadingTeam >= 0) ? 1.15f : 1.0f;

    if (g_aiShotMan && g_hasShotSnapshot) {
        for (int d = 0; d < kNumDiffs; ++d) {
            const size_t base = static_cast<size_t>(d) * kShotProfileStride;
            const auto& v = g_vanillaShot[d];

            float wormDied     = v.wormDied;
            float vehDestroyed = v.vehDestroyed;
            float friendlyPen  = v.friendlyPen;
            float closeVeh     = v.closeVehBonus;
            float closeCur     = v.closeCurPen;
            float dangerPen    = v.dangerPen;
            float maxTestSec   = v.maxTestSec;
            float err[8];
            for (int i = 0; i < 8; ++i) err[i] = v.err[i];
            float minRng       = v.minScoreRng;
            float maxRng       = v.maxScoreRng;
            float maxGunErr    = v.maxGunErr;
            float craftCh      = v.craftChance;
            float dismCh       = v.dismChance;

            if (s.enabled) {
                if (s.smartAim) {
                    wormDied     *= kKillMult[d] * adaptKillBonus;
                    vehDestroyed *= (d >= 3 ? 1.60f : 1.25f);
                    friendlyPen  *= (d >= 2 ? 1.50f : 1.20f);
                    // Strongly penalize self-danger (e.g. standing near own Holy Hand Grenade)
                    dangerPen    *= 1.65f * adaptCoverMult;
                    // Do NOT over-penalize attacking nearby enemies (prevents ignoring close foes
                    // in favor of cross-map sky shots)
                    closeCur     *= 0.85f;

                    const float es = kAimErrScale[d];
                    for (int i = 0; i < 8; ++i) err[i] *= es;
                    maxGunErr *= es;

                    if (minRng < kMinScoreRng[d]) minRng = kMinScoreRng[d];
                    if (maxRng < minRng)          maxRng = 1.0f;

                    // Phase 3: In scarce/transient arsenals or after a Skip Go, relax acceptance
                    // thresholds so the AI takes viable imperfect shots instead of passing turns.
                    if (s.noSkipFallback) {
                        const auto& a = projectwmd::addr::Get();
                        void* turnStats = a.g_turnstats ? *reinterpret_cast<void* const*>(a.g_turnstats) : nullptr;
                        int32_t activeTeam = -1;
                        if (turnStats) std::memcpy(&activeTeam, static_cast<const uint8_t*>(turnStats) + 0x40, sizeof(int32_t));
                        if (activeTeam >= 0 && activeTeam < kMaxTeams) {
                            const auto& tt = g_adapt.teams[activeTeam];
                            if (tt.scarceArsenal || tt.transientArsenal || tt.consecutiveSkips > 0) {
                                const float relaxCap = (tt.consecutiveSkips > 0) ? 0.20f : 0.45f;
                                if (minRng > relaxCap) minRng = relaxCap;
                                if (tt.consecutiveSkips > 0) {
                                    // Cornered/stuck worm: allow point-blank / risky shots instead of infinite Skip Go
                                    dangerPen = v.dangerPen * 0.40f;
                                    closeCur  = v.closeCurPen * 0.35f;
                                } else {
                                    dangerPen = v.dangerPen * 1.20f;
                                }
                            }
                        }
                    }
                }
                if (s.smartVehicles) {
                    // Gently trim blind vehicle-chasing while keeping vehicle combat attractive
                    closeVeh *= 0.80f;
                }
                if (s.fastSteps > 1) {
                    const float maxT = (s.fastSteps >= 20) ? 5.5f : 9.0f;
                    if (maxTestSec > maxT) maxTestSec = maxT;
                }
                if (projectwmd::wild_modes::IsCraftingDisabledForMatch()) {
                    // Force both craft & dismantle chances < 0 when the active mode forbids crafting
                    craftCh = -1.0f;
                    dismCh  = -1.0f;
                } else if (s.smartCrafting) {
                    if (craftCh < kCraftChance[d]) craftCh = kCraftChance[d];
                    // Always keep vanilla ChanceToDismantle < 0 so vanilla's random dismantle
                    // branch never triggers (even if rand() == 0.0f); our hook handles dismantling.
                    dismCh = -1.0f;
                }
            }

            AtF(g_aiShotMan, base + 0xD74) = wormDied;
            AtF(g_aiShotMan, base + 0xD78) = vehDestroyed;
            AtF(g_aiShotMan, base + 0xD9C) = friendlyPen;
            AtF(g_aiShotMan, base + 0xDC4) = closeVeh;
            AtF(g_aiShotMan, base + 0xDE0) = closeCur;
            AtF(g_aiShotMan, base + 0xE34) = dangerPen;
            AtF(g_aiShotMan, base + 0xE58) = maxTestSec;
            for (int i = 0; i < 8; ++i) AtF(g_aiShotMan, base + 0xE5C + static_cast<size_t>(i) * 4) = err[i];
            AtF(g_aiShotMan, base + 0xE7C) = minRng;
            AtF(g_aiShotMan, base + 0xE80) = maxRng;
            AtF(g_aiShotMan, base + 0xE84) = maxGunErr;
            AtF(g_aiShotMan, base + 0xEB0) = craftCh;
            AtF(g_aiShotMan, base + 0xEB4) = dismCh;
        }
    }

    if (g_aiNodeMan && g_hasNodeSnapshot) {
        for (int d = 0; d < kNumDiffs; ++d) {
            const size_t base = static_cast<size_t>(d) * kNodeProfileStride;
            const auto& v = g_vanillaNode[d];

            float vehSafe  = v.vehSafeBonus;
            float moveSec  = v.moveSec;
            float crateSec = v.crateSec;
            float shotSec  = v.shotSec;
            float flyStart = v.maxFlyStart;
            float flyLand  = v.maxFlyLand;

            if (s.enabled) {
                // Note: Keep VehicleSafeOccupantBonus at vanilla (1.0x) so an AI inside a Mech
                // with no melee target in range will exit and fight on foot instead of jumping in place.
                if (s.fastSteps > 1) {
                    const float capMove  = (s.fastSteps >= 20) ? 2.5f : 4.0f;
                    const float capCrate = (s.fastSteps >= 20) ? 1.2f : 2.2f;
                    if (moveSec  > capMove)  moveSec  = capMove;
                    if (crateSec > capCrate) crateSec = capCrate;
                    // Keep post-shot retreat thinking >= 2.5s so the AI finds a safe retreat path
                    // instead of running straight onto its own Holy Hand Grenade!
                    if (shotSec < 2.5f) shotSec = 2.5f;
                }
            }

            AtF(g_aiNodeMan, base + 0x4B39C) = vehSafe;
            AtF(g_aiNodeMan, base + 0x4B3D4) = moveSec;
            AtF(g_aiNodeMan, base + 0x4B3D8) = crateSec;
            AtF(g_aiNodeMan, base + 0x4B3DC) = shotSec;
            AtF(g_aiNodeMan, base + 0x4B3E0) = flyStart;
            AtF(g_aiNodeMan, base + 0x4B3E4) = flyLand;
        }
    }
}

void UpdateAdaptiveAnalysis() {
    const auto& a = projectwmd::addr::Get();
    if (!a.resolved || !a.g_teamman) return;
    void* teamMan = *reinterpret_cast<void* const*>(a.g_teamman);
    if (!teamMan) return;

    if (teamMan != g_adapt.lastTeamMan) {
        g_adapt = AdaptiveState{};
        g_adapt.lastTeamMan = teamMan;
    }

    const size_t stride = GetTeamDataStride();
    uint8_t td[kMaxTeamDataBytes];

    int totalAlive  = 0;
    int bestTeam    = -1;
    int bestAlive   = -1;
    int activeTeams = 0;

    for (int t = 0; t < kMaxTeams; ++t) {
        if (!ReadTeamDataDecrypted(teamMan, t, td, stride)) continue;
        const int alive = CountAliveWorms(td);
        g_adapt.teams[t].aliveWorms = alive;
        if (alive > 0) {
            ++activeTeams;
            totalAlive += alive;
            if (alive > bestAlive) {
                bestAlive = alive;
                bestTeam  = t;
            }
        }
    }

    if (activeTeams < 2) return;
    g_adapt.leadingTeam = bestTeam;

    if (g_adapt.prevTotalAlive >= 0) {
        const int deaths = g_adapt.prevTotalAlive - totalAlive;
        if (deaths >= 2) {
            ++g_adapt.rapidKillTurns;
            g_adapt.quietTurns = 0;
        } else if (deaths == 0) {
            ++g_adapt.quietTurns;
        } else {
            g_adapt.quietTurns = 0;
        }
    }
    g_adapt.prevTotalAlive = totalAlive;

    const bool newCamper = (g_adapt.quietTurns >= 3);
    const bool newAggr   = (g_adapt.rapidKillTurns >= 1);
    const bool changed   = (newCamper != g_adapt.enemyCamper) || (newAggr != g_adapt.enemyAggressive);
    g_adapt.enemyCamper     = newCamper;
    g_adapt.enemyAggressive = newAggr;

    if ((changed || !g_adapt.loggedStyle) && g_log) {
        g_adapt.loggedStyle = true;
        g_log("[SmartAI][Adaptive] Leader=Team%d (alive=%d) style=%s%s%s",
              g_adapt.leadingTeam, bestAlive,
              g_adapt.enemyCamper ? "Camper(flank+) " : "",
              g_adapt.enemyAggressive ? "Aggressive(cover+) " : "",
              (!g_adapt.enemyCamper && !g_adapt.enemyAggressive) ? "Balanced" : "");
    }
}

// ============================================================================
// Engine Hooks
// ============================================================================
using OrigParseCharFn       = void(__fastcall*)(void* self);
using OrigChooseShotFn      = void(__thiscall*)(void* shotMan, uint32_t flag);
using OrigPerformCraftingFn = void(__thiscall*)(void* shotMan, int teamIdx);
using OrigBuildEquipListFn  = void(__fastcall*)(void* equipPicker);
using CraftingManGetFn      = void*(__cdecl*)();
using CanDismantleFn        = uint32_t(__thiscall*)(void* craftingMan, int teamIdx, int equipId);
using StartDismantleFn      = void(__thiscall*)(void* craftingMan, int teamIdx, int equipId, int unk0);
using OrigAiCraftEnFn       = uint8_t(__thiscall*)(void* craftingMan, uint32_t teamIdx);
using IsEquipUsableFn       = uint8_t(__thiscall*)(void* teamMan, int teamIdx, int equipId, uint8_t checkAmmo);

struct EquipPickerEntry {
    uint32_t equipId;
    int32_t  weight;
};

bool IsDiggingTool(int eq) {
    return eq == WEP_BLOWTORCH || eq == WEP_FLAMETHROWER ||
           eq == WEP_FULL_BLOWTORCH || eq == WEP_TUNNEL_KIT;
}

bool IsBasicSpamWeapon(int eq) {
    return eq == WEP_BAZOOKA || eq == WEP_GRENADE || eq == WEP_CLUSTER_BOMB ||
           eq == WEP_SHOTGUN || eq == WEP_UZI;
}

bool IsMeleeWaterFinisher(int eq) {
    return eq == WEP_FIRE_PUNCH || eq == WEP_BASEBALL_BAT || eq == WEP_PROD ||
           eq == WEP_FURIOUS_PROD || eq == WEP_MEGA_PUNCH ||
           eq == WEP_ALLOY_BAT || eq == WEP_DOUBLE_PROD || eq == WEP_FLAMING_BAT;
}

bool IsCraftedOffensiveWeapon(int eq) {
    if (eq < WEP_FURIOUS_PROD || eq >= WEP_VEHICLE_START) return false;
    switch (eq) {
        case WEP_COMBAT_CHUTE:
        case WEP_WORM_SEL_ADV:
        case WEP_JETPACK_DROP:
        case WEP_FULL_BLOWTORCH:
        case WEP_ROPE_PRO:
        case WEP_SAFE_TELEPORT:
        case WEP_BALLOON:
        case WEP_ROPE_EASY:
        case WEP_TUNNEL_KIT:
        case WEP_GIRDER_GIRTH:
            return false;
        default:
            return true;
    }
}

bool IsSpecialVanillaWeapon(int eq) {
    switch (eq) {
        case WEP_BANANA_BOMB:
        case WEP_HOLY_HAND:
        case WEP_DYNAMITE:
        case WEP_SHEEP:
        case WEP_SUPER_SHEEP:
        case WEP_OLD_LADY:
        case WEP_AIR_STRIKE:
        case WEP_BUNKER_BUSTER:
        case WEP_HOMING:
        case WEP_CONCRETE_DONK:
        case WEP_ARMAGEDDON:
        case WEP_SHEEP_ROPE:
        case WEP_CARPET_BOMB:
        case WEP_DODGY_PHONE:
        case WEP_OMG_STRIKE:
        case WEP_DRONE:
        case WEP_W1_ROCKET:
            return true;
        default:
            return false;
    }
}

bool IsIndirectObstacleWeapon(int eq) {
    switch (eq) {
        case WEP_AIR_STRIKE:
        case WEP_HOMING:
        case WEP_BUNKER_BUSTER:
        case WEP_CARPET_BOMB:
        case WEP_OMG_STRIKE:
        case WEP_DRONE:
        case WEP_CONCRETE_DONK:
        case WEP_DEMON_STRIKE:
        case WEP_HOMING_CLUSTILE:
        case WEP_ANGRY_DONKEY:
        case WEP_TRIPLE_BUNKER:
        case WEP_STINK_CARPET:
        case WEP_OMGLOL_STRIKE:
        case WEP_MINE_STRIKE:
        case WEP_MEGA_BUNKER:
        case WEP_FREEDOM_STRIKE:
        case WEP_MAGNETIC_DRONE:
            return true;
        default:
            return false;
    }
}

bool IsUtilityOrMobility(int eq) {
    if (IsDiggingTool(eq)) return true;
    switch (eq) {
        case WEP_JETPACK:
        case WEP_PARACHUTE:
        case WEP_SENTRY_GUN:
        case WEP_ELECTROMAGNET:
        case WEP_GIRDER:
        case WEP_NINJA_ROPE:
        case WEP_TELEPORT:
        case WEP_WORM_SELECT:
        case WEP_SKIP_GO:
        case WEP_COMBAT_CHUTE:
        case WEP_WORM_SEL_ADV:
        case WEP_JETPACK_DROP:
        case WEP_ROPE_PRO:
        case WEP_SAFE_TELEPORT:
        case WEP_BALLOON:
        case WEP_ROPE_EASY:
        case WEP_GIRDER_GIRTH:
            return true;
        default:
            return false;
    }
}

void __fastcall Hook_AIEquipPicker_BuildEquipList(void* equipPicker, void*) {
    const auto& a = projectwmd::addr::Get();
    auto orig = reinterpret_cast<OrigBuildEquipListFn>(a.fn_aiequip_build_orig);
    orig(equipPicker);
    if (!equipPicker) return;

    const SmartAiSettings s = ReadSettings();
    if (!s.enabled || !s.smartAim) return;

    auto* base = static_cast<uint8_t*>(equipPicker);
    uint32_t count = *reinterpret_cast<const uint32_t*>(base + g_equipCountOff);
    if (count > static_cast<uint32_t>(kEquipCount)) return;

    auto* entries = reinterpret_cast<EquipPickerEntry*>(base + g_equipEntriesOff);
    ++g_pickerTurn;

    // Phase 2: Mode-agnostic inventory reconciliation via TeamData + native fn_equip_is_usable.
    // Any usable weapon dropped by vanilla's mood table or low-ammo penalty is re-injected so
    // the AI always evaluates what the game actually allows it to use this turn.
    int injectedCnt = 0;
    int usableOffensiveCnt = 0;
    bool isTransient = false;
    int activeTeam = -1;

    if (s.adaptiveInventory && a.g_teamman && a.g_turnstats) {
        void* teamMan   = *reinterpret_cast<void* const*>(a.g_teamman);
        void* turnStats = *reinterpret_cast<void* const*>(a.g_turnstats);
        if (teamMan && turnStats) {
            std::memcpy(&activeTeam, static_cast<const uint8_t*>(turnStats) + 0x40, sizeof(int32_t));
            uint8_t td[kMaxTeamDataBytes];
            if (activeTeam >= 0 && activeTeam < kMaxTeams &&
                ReadTeamDataDecrypted(teamMan, activeTeam, td, GetTeamDataStride())) {

                // Detect transient/rotating arsenals (unused ammo disappearing between turns)
                auto& tt = g_adapt.teams[activeTeam];
                if (tt.hasPrevAmmo) {
                    int vanishedSlots = 0;
                    for (int eq = 0; eq < WEP_VEHICLE_START; ++eq) {
                        if (eq == WEP_SKIP_GO || eq == WEP_PARACHUTE) continue;
                        if (tt.prevAmmo[eq] > 0u && td[OFF_TD_AMMO_ARR + eq] == 0u) {
                            ++vanishedSlots;
                        }
                    }
                    if (vanishedSlots >= 2) {
                        tt.transientArsenal = true;
                    }
                }
                for (int eq = 0; eq < WEP_VEHICLE_START; ++eq) {
                    tt.prevAmmo[eq] = td[OFF_TD_AMMO_ARR + eq];
                }
                tt.hasPrevAmmo = true;
                isTransient = tt.transientArsenal;

                auto isUsableFn = reinterpret_cast<IsEquipUsableFn>(a.fn_equip_is_usable);
                for (int eq = 0; eq < WEP_VEHICLE_START; ++eq) {
                    if (eq == WEP_SKIP_GO || eq == WEP_WORM_SELECT || eq == WEP_WORM_SEL_ADV) continue;
                    // Always require non-zero ammo and zero delay in decrypted TeamData first,
                    // because fn_equip_is_usable skips ammo checks for flagged equips.
                    if (td[OFF_TD_AMMO_ARR + eq] == 0u || td[OFF_TD_DELAY_ARR + eq] != 0u) continue;
                    const bool usable = isUsableFn ? (isUsableFn(teamMan, activeTeam, eq, 1) != 0u) : true;
                    if (!usable) continue;

                    const bool isUtil = IsUtilityOrMobility(eq);
                    if (!isUtil) ++usableOffensiveCnt;

                    bool already = false;
                    for (uint32_t j = 0; j < count; ++j) {
                        if (static_cast<int>(entries[j].equipId) == eq) {
                            already = true;
                            break;
                        }
                    }
                    if (!already && count < static_cast<uint32_t>(kEquipCount)) {
                        entries[count].equipId = static_cast<uint32_t>(eq);
                        entries[count].weight  = isUtil ? 25 : 800;
                        ++count;
                        ++injectedCnt;
                    }
                }
                if (injectedCnt > 0) {
                    *reinterpret_cast<uint32_t*>(base + g_equipCountOff) = count;
                }
            }
        }
    }

    if (count == 0u) return;

    const bool scarceMode = (usableOffensiveCnt > 0 && usableOffensiveCnt <= 3) || isTransient;
    if (activeTeam >= 0 && activeTeam < kMaxTeams) {
        g_adapt.teams[activeTeam].scarceArsenal = (usableOffensiveCnt > 0 && usableOffensiveCnt <= 3);
    }

    // Separate queues so freshly crafted weapons ALWAYS get tested first (never drowned out
    // by 15 vanilla weapons), alongside 1 obstacle-bypass weapon and 1 melee/water finisher.
    int craftedIdx[kEquipCount];
    int craftedCnt = 0;
    int specialIdx[kEquipCount];
    int specialCnt = 0;
    int indirectIdx[16];
    int indirectCnt = 0;
    int meleeIdx[16];
    int meleeCnt = 0;

    for (uint32_t i = 0; i < count; ++i) {
        const int eq = static_cast<int>(entries[i].equipId);
        int32_t& w = entries[i].weight;

        // Phase 4: Demote vehicle weapons from -1 (must-test) to 1 whenever hand-held
        // offensive weapons exist, so PickNextEquip never burns the shot-testing budget on
        // 7 vehicle entries before testing the worm's actual rolled weapons & escape utilities.
        if (eq >= WEP_VEHICLE_START) {
            if (s.noSkipFallback && usableOffensiveCnt > 0) {
                w = 1;
            }
            continue;
        }

        if (scarceMode && !IsUtilityOrMobility(eq)) {
            // In scarce/transient arsenals, test EVERY available offensive weapon
            w = -1;
        } else if (scarceMode && (eq == WEP_TELEPORT || eq == WEP_SAFE_TELEPORT ||
                                  eq == WEP_JETPACK || eq == WEP_JETPACK_DROP ||
                                  eq == WEP_NINJA_ROPE || eq == WEP_ROPE_PRO || eq == WEP_ROPE_EASY)) {
            // Keep escape/mobility utilities above vehicle placeholders (weight 1)
            if (w > 0 && w < 200) w = 200;
        }

        if (IsDiggingTool(eq)) {
            w = 1;
        } else if (IsCraftedOffensiveWeapon(eq)) {
            if (w > 0) w = std::min<int32_t>(20000, w * 10);
            if (craftedCnt < kEquipCount) craftedIdx[craftedCnt++] = static_cast<int>(i);
            if (IsIndirectObstacleWeapon(eq) && indirectCnt < 16) {
                indirectIdx[indirectCnt++] = static_cast<int>(i);
            }
            if (IsMeleeWaterFinisher(eq) && meleeCnt < 16) {
                meleeIdx[meleeCnt++] = static_cast<int>(i);
            }
        } else if (IsBasicSpamWeapon(eq)) {
            if (w >= 0) w = std::max<int32_t>(1, w / 3);
        } else if (IsMeleeWaterFinisher(eq)) {
            if (w > 0) w = std::min<int32_t>(10000, w * 4);
            if (meleeCnt < 16) meleeIdx[meleeCnt++] = static_cast<int>(i);
        } else if (IsSpecialVanillaWeapon(eq)) {
            if (w > 0) w = std::min<int32_t>(10000, w * 4);
            if (specialCnt < kEquipCount) specialIdx[specialCnt++] = static_cast<int>(i);
            if (IsIndirectObstacleWeapon(eq) && indirectCnt < 16) {
                indirectIdx[indirectCnt++] = static_cast<int>(i);
            }
        }
    }

    if (craftedCnt > 0) {
        const int idx = craftedIdx[g_pickerTurn % static_cast<uint32_t>(craftedCnt)];
        entries[idx].weight = -1;
    } else if (specialCnt > 0) {
        const int idx = specialIdx[g_pickerTurn % static_cast<uint32_t>(specialCnt)];
        entries[idx].weight = -1;
    }
    if (meleeCnt > 0) {
        const int idx = meleeIdx[g_pickerTurn % static_cast<uint32_t>(meleeCnt)];
        entries[idx].weight = -1;
    }
    if (indirectCnt > 0) {
        const int idx = indirectIdx[g_pickerTurn % static_cast<uint32_t>(indirectCnt)];
        entries[idx].weight = -1;
    }

    if (g_log && (g_pickerTurn <= 12u || injectedCnt > 0)) {
        char listBuf[160];
        int pos = 0;
        const uint32_t showN = std::min<uint32_t>(count, 16u);
        for (uint32_t i = 0; i < showN && pos + 16 < static_cast<int>(sizeof(listBuf)); ++i) {
            pos += std::snprintf(listBuf + pos, sizeof(listBuf) - pos, "%s%u:%d",
                                 i ? "," : "", entries[i].equipId, entries[i].weight);
        }
        if (pos == 0) std::snprintf(listBuf, sizeof(listBuf), "none");
        g_log("[SmartAI][Turn] #%u team=%d: total=%u injected=%d off=%d scarce=%d trans=%d [%s]",
              g_pickerTurn, activeTeam, count, injectedCnt, usableOffensiveCnt,
              scarceMode ? 1 : 0, isTransient ? 1 : 0, listBuf);
    }
}

void __fastcall Hook_AIShotMan_ParseCpuCharacter(void* shotMan, void*) {
    const auto& a = projectwmd::addr::Get();
    auto orig = reinterpret_cast<OrigParseCharFn>(a.fn_aishotman_parse_char_orig);
    orig(shotMan);
    if (!shotMan) return;

    g_aiShotMan = shotMan;
    for (int d = 0; d < kNumDiffs; ++d) {
        const size_t base = static_cast<size_t>(d) * kShotProfileStride;
        auto& v = g_vanillaShot[d];
        v.wormDied      = AtF(shotMan, base + 0xD74);
        v.vehDestroyed  = AtF(shotMan, base + 0xD78);
        v.friendlyPen   = AtF(shotMan, base + 0xD9C);
        v.closeVehBonus = AtF(shotMan, base + 0xDC4);
        v.closeCurPen   = AtF(shotMan, base + 0xDE0);
        v.dangerPen     = AtF(shotMan, base + 0xE34);
        v.maxTestSec    = AtF(shotMan, base + 0xE58);
        for (int i = 0; i < 8; ++i) v.err[i] = AtF(shotMan, base + 0xE5C + static_cast<size_t>(i) * 4);
        v.minScoreRng   = AtF(shotMan, base + 0xE7C);
        v.maxScoreRng   = AtF(shotMan, base + 0xE80);
        v.maxGunErr     = AtF(shotMan, base + 0xE84);
        v.craftChance   = AtF(shotMan, base + 0xEB0);
        v.dismChance    = AtF(shotMan, base + 0xEB4);
    }
    g_hasShotSnapshot = true;
    SyncAiProfiles();
    if (g_log) {
        g_log("[SmartAI] Captured & tuned AIShotMan 5-tier CpuCharacter profiles (%p) [d4: kill=%.1f maxT=%.2f craft=%.2f dism=%.2f]",
              shotMan, g_vanillaShot[4].wormDied, g_vanillaShot[4].maxTestSec,
              g_vanillaShot[4].craftChance, g_vanillaShot[4].dismChance);
    }
}

void __fastcall Hook_AINodeMan_ParseCpuCharacter(void* nodeMan, void*) {
    const auto& a = projectwmd::addr::Get();
    auto orig = reinterpret_cast<OrigParseCharFn>(a.fn_ainodeman_parse_char_orig);
    orig(nodeMan);
    if (!nodeMan) return;

    g_aiNodeMan = nodeMan;
    for (int d = 0; d < kNumDiffs; ++d) {
        const size_t base = static_cast<size_t>(d) * kNodeProfileStride;
        auto& v = g_vanillaNode[d];
        v.vehSafeBonus = AtF(nodeMan, base + 0x4B39C);
        v.moveSec      = AtF(nodeMan, base + 0x4B3D4);
        v.crateSec     = AtF(nodeMan, base + 0x4B3D8);
        v.shotSec      = AtF(nodeMan, base + 0x4B3DC);
        v.maxFlyStart  = AtF(nodeMan, base + 0x4B3E0);
        v.maxFlyLand   = AtF(nodeMan, base + 0x4B3E4);
    }
    g_hasNodeSnapshot = true;
    SyncAiProfiles();
    if (g_log) {
        g_log("[SmartAI] Captured & tuned AINodeMan 5-tier CpuCharacter profiles (%p) [d4: veh=%.1f mov=%.2f crt=%.2f sht=%.2f fly=%.1f/%.1f]",
              nodeMan, g_vanillaNode[4].vehSafeBonus, g_vanillaNode[4].moveSec,
              g_vanillaNode[4].crateSec, g_vanillaNode[4].shotSec,
              g_vanillaNode[4].maxFlyStart, g_vanillaNode[4].maxFlyLand);
    }
}

void __fastcall Hook_AIShotMan_ChooseShot(void* shotMan, void*, uint32_t flag) {
    const auto& a = projectwmd::addr::Get();
    auto orig = reinterpret_cast<OrigChooseShotFn>(a.fn_aishotman_choose_shot_orig);
    const SmartAiSettings s = ReadSettings();
    if (s.enabled && s.adaptiveTactics) {
        UpdateAdaptiveAnalysis();
    }
    SyncAiProfiles();
    orig(shotMan, flag);

    if (shotMan) {
        const auto* base = static_cast<const uint8_t*>(shotMan);
        const uint32_t goodShots = *reinterpret_cast<const uint32_t*>(base + 0xD58);
        const int32_t  selIdx    = *reinterpret_cast<const int32_t*>(base + 0xD5C);
        const int32_t* selShot   = *reinterpret_cast<const int32_t* const*>(base + 0xD60);
        const int32_t  selEquip  = (selIdx >= 0 && selShot) ? selShot[1] : -1;

        if (s.noSkipFallback && a.g_turnstats) {
            void* turnStats = *reinterpret_cast<void* const*>(a.g_turnstats);
            int32_t activeTeam = -1;
            if (turnStats) std::memcpy(&activeTeam, static_cast<const uint8_t*>(turnStats) + 0x40, sizeof(int32_t));
            if (activeTeam >= 0 && activeTeam < kMaxTeams) {
                if (selEquip == WEP_SKIP_GO || selEquip < 0) {
                    ++g_adapt.teams[activeTeam].consecutiveSkips;
                } else {
                    g_adapt.teams[activeTeam].consecutiveSkips = 0;
                }
            }
        }

        if (g_log) {
            static uint32_t s_shotLog = 0;
            ++s_shotLog;
            if (goodShots == 0u || selEquip == WEP_SKIP_GO || selEquip < 0 || s_shotLog <= 12u) {
                g_log("[SmartAI][Shot] #%u: flag=%u goodShots=%u selIdx=%d equip=%d",
                      s_shotLog, flag, goodShots, selIdx, selEquip);
            }
        }
    }
}

uint8_t __fastcall Hook_AI_IsCraftingEnabled(void* craftMan, void*, uint32_t teamIdx) {
    if (projectwmd::wild_modes::IsCraftingDisabledForMatch()) {
        return 0;
    }
    const auto& a = projectwmd::addr::Get();
    auto orig = reinterpret_cast<OrigAiCraftEnFn>(a.fn_ai_craft_en_orig);
    return orig ? orig(craftMan, teamIdx) : 0;
}

// Core mobility/utility and high-value special weapons that the AI should NOT dismantle
bool IsProtectedEquip(int equipId) {
    if (IsMeleeWaterFinisher(equipId) || IsSpecialVanillaWeapon(equipId) || IsCraftedOffensiveWeapon(equipId)) {
        return true;
    }
    switch (equipId) {
        case WEP_JETPACK:
        case WEP_PARACHUTE:
        case WEP_SENTRY_GUN:
        case WEP_ELECTROMAGNET:
        case WEP_GIRDER:
        case WEP_NINJA_ROPE:
        case WEP_TELEPORT:
        case WEP_WORM_SELECT:
        case WEP_SKIP_GO:
            return true;
        default:
            return false;
    }
}

void __fastcall Hook_AIShotMan_PerformCrafting(void* shotMan, void*, int teamIdx) {
    const auto& a = projectwmd::addr::Get();
    auto orig = reinterpret_cast<OrigPerformCraftingFn>(a.fn_aishotman_perform_crafting_orig);

    if (projectwmd::wild_modes::IsCraftingDisabledForMatch()) {
        return; // Never invoke orig(shotMan, teamIdx) when mode forbids crafting
    }

    const SmartAiSettings s = ReadSettings();
    if (!s.enabled || !s.smartCrafting) {
        orig(shotMan, teamIdx);
        return;
    }

    // 1. Let vanilla craft first (with boosted ChanceToCraft and ChanceToDismantle = 0 so
    //    vanilla's infinite-loop dismantle code never triggers).
    orig(shotMan, teamIdx);

    // 2. If nothing is currently crafting/dismantling, deterministically dismantle a surplus weapon
    //    so the AI steadily builds ingredients for future turns.
    if (teamIdx >= 0 && teamIdx < kMaxTeams && a.g_teamman &&
        a.fn_craftingman_get && a.fn_craftingman_can_dismantle && a.fn_craftingman_start_dismantle) {
        void* teamMan = *reinterpret_cast<void* const*>(a.g_teamman);
        auto getCraftMan = reinterpret_cast<CraftingManGetFn>(a.fn_craftingman_get);
        void* craftMan = getCraftMan();
        if (teamMan && craftMan) {
            const size_t stride = GetTeamDataStride();
            uint8_t td[kMaxTeamDataBytes];
            if (ReadTeamDataDecrypted(teamMan, teamIdx, td, stride)) {
                auto canDism   = reinterpret_cast<CanDismantleFn>(a.fn_craftingman_can_dismantle);
                auto startDism = reinterpret_cast<StartDismantleFn>(a.fn_craftingman_start_dismantle);

                const int lastEq = g_adapt.teams[teamIdx].lastDismantledEquip;
                int bestEquip = -1;
                int bestPrio  = -1;
                for (int eq = 0; eq < WEP_FURIOUS_PROD; ++eq) {
                    if (IsProtectedEquip(eq)) continue;
                    const uint8_t ammo = td[OFF_TD_AMMO_ARR + static_cast<size_t>(eq)];
                    if (ammo == 0u) continue;
                    // CanDismantleWeapon returns 0 only if no craft/dismantle is in progress AND eq is dismantlable
                    if (canDism(craftMan, teamIdx, eq) != 0u) continue;

                    int prio = 0;
                    if (ammo >= 3u && ammo < 0xFEu) prio = 300 + static_cast<int>(ammo);
                    else if (ammo == 2u)            prio = 200;
                    else if (ammo == 0xFFu)         prio = 150;
                    else                            continue;

                    // Rotate away from the last dismantled weapon so the AI doesn't strip one slot dry
                    if (eq == lastEq) prio -= 120;

                    if (prio > bestPrio) {
                        bestPrio  = prio;
                        bestEquip = eq;
                    }
                }

                if (bestEquip >= 0) {
                    startDism(craftMan, teamIdx, bestEquip, 0);
                    g_adapt.teams[teamIdx].lastDismantledEquip = bestEquip;
                    ++g_adapt.teams[teamIdx].totalDismantles;
                    if (g_log) {
                        g_log("[SmartAI][Craft] Team %d dismantled surplus equipId=%d (total=%d)",
                              teamIdx, bestEquip, g_adapt.teams[teamIdx].totalDismantles);
                    }
                }
            }
        }
    }
}

} // namespace

void Init(const ModRegistry* mods, LogFn logFn) {
    g_mods = mods;
    g_log  = logFn;
    g_aiShotMan       = nullptr;
    g_aiNodeMan       = nullptr;
    g_hasShotSnapshot = false;
    g_hasNodeSnapshot = false;
    g_adapt           = AdaptiveState{};
    g_tickCounter     = 0;
}

bool InstallHooks(PatchCallSiteFn patchCallSite) {
    if (!patchCallSite) return false;
    const auto& a = projectwmd::addr::Get();

    // Note: Do NOT hook AIMan::CheckTimeout — AINodeMan::StepSearch expects 1 step/tick
    // and running multiple steps in a single frame can stall the engine's simulation loop.
    // Fast Thinking instead caps the native MoveThinkingSecs / MaxTestSecs timers safely.
    const bool okShotChar = (a.cs_aishotman_parse_char && a.fn_aishotman_parse_char_orig)
        ? patchCallSite(a.cs_aishotman_parse_char, nullptr, reinterpret_cast<void*>(&Hook_AIShotMan_ParseCpuCharacter))
        : false;
    const bool okNodeChar = (a.cs_ainodeman_parse_char && a.fn_ainodeman_parse_char_orig)
        ? patchCallSite(a.cs_ainodeman_parse_char, nullptr, reinterpret_cast<void*>(&Hook_AINodeMan_ParseCpuCharacter))
        : false;
    const bool okChoose = (a.cs_aishotman_choose_shot && a.fn_aishotman_choose_shot_orig)
        ? patchCallSite(a.cs_aishotman_choose_shot, nullptr, reinterpret_cast<void*>(&Hook_AIShotMan_ChooseShot))
        : false;
    const bool okCraft = (a.cs_aishotman_perform_crafting && a.fn_aishotman_perform_crafting_orig)
        ? patchCallSite(a.cs_aishotman_perform_crafting, nullptr, reinterpret_cast<void*>(&Hook_AIShotMan_PerformCrafting))
        : false;

    int equipPickPatched = 0;
    if (a.fn_aiequip_build_orig) {
        // Dynamically detect exact count/entries offsets from `MOV DWORD PTR [ESI + disp32], 0`
        // and `MOV DWORD PTR [ESI + idx*8 + disp32], reg` (89 /r mod=10 rm=100 sib=(scale=8,base=ESI)).
        const auto* fn = reinterpret_cast<const uint8_t*>(a.fn_aiequip_build_orig);
        for (size_t i = 0; i + 10 <= 32; ++i) {
            if (fn[i] == 0xC7 && fn[i + 1] == 0x86 &&
                fn[i + 6] == 0x00 && fn[i + 7] == 0x00 && fn[i + 8] == 0x00 && fn[i + 9] == 0x00) {
                uint32_t off = 0;
                std::memcpy(&off, fn + i + 2, sizeof(uint32_t));
                if (off >= 0x420 && off < 0x2000) {
                    g_equipCountOff   = off;
                    g_equipEntriesOff = off - 0x420;
                    break;
                }
            }
        }
        for (size_t i = 0x80; i + 7 <= 0x220; ++i) {
            if (fn[i] == 0x89 && (fn[i + 1] & 0xC7u) == 0x84u && (fn[i + 2] & 0xC7u) == 0xC6u) {
                uint32_t off = 0;
                std::memcpy(&off, fn + i + 3, sizeof(uint32_t));
                if (off >= 0x400 && off < g_equipCountOff) {
                    g_equipEntriesOff = off;
                    break;
                }
            }
        }
        if (a.cs_aiequip_build_1 && patchCallSite(a.cs_aiequip_build_1, nullptr, reinterpret_cast<void*>(&Hook_AIEquipPicker_BuildEquipList))) {
            ++equipPickPatched;
        }
        if (a.cs_aiequip_build_2 && patchCallSite(a.cs_aiequip_build_2, nullptr, reinterpret_cast<void*>(&Hook_AIEquipPicker_BuildEquipList))) {
            ++equipPickPatched;
        }
    }

    int aiCraftGatePatched = 0;
    if (a.fn_ai_craft_en_orig) {
        if (a.cs_ai_craft_en_1 && patchCallSite(a.cs_ai_craft_en_1, nullptr, reinterpret_cast<void*>(&Hook_AI_IsCraftingEnabled))) ++aiCraftGatePatched;
        if (a.cs_ai_craft_en_2 && patchCallSite(a.cs_ai_craft_en_2, nullptr, reinterpret_cast<void*>(&Hook_AI_IsCraftingEnabled))) ++aiCraftGatePatched;
        if (a.cs_ai_craft_en_3 && patchCallSite(a.cs_ai_craft_en_3, nullptr, reinterpret_cast<void*>(&Hook_AI_IsCraftingEnabled))) ++aiCraftGatePatched;
    }

    if (g_log) {
        g_log("[SmartAI] Hooks installed: ShotChar=%d NodeChar=%d ChooseShot=%d PerformCraft=%d CraftGate=%d/3 EquipPicker=%d/2 (cnt=0x%X ent=0x%X)",
              okShotChar ? 1 : 0, okNodeChar ? 1 : 0, okChoose ? 1 : 0, okCraft ? 1 : 0,
              aiCraftGatePatched, equipPickPatched, g_equipCountOff, g_equipEntriesOff);
    }
    return okShotChar && okNodeChar;
}

void OnTurnLogicTick() {
    if ((++g_tickCounter & 63u) != 0u) return; // ~1Hz lightweight sync
    SyncAiProfiles();
}

} // namespace projectwmd::smart_ai
