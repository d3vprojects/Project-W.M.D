#include "modules/wild_modes/wild_modes.h"

#include "core/addresses.h"
#include "core/core_qol.h"
#include "core/lua_runtime.h"
#include "core/mod_registry.h"
#include "core/mode_registry.h"
#include "modules/visual_remaster/visual_remaster.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <random>
#include <vector>

namespace projectwmd {
namespace wild_modes {

namespace {

// ============================================================================
// Ghidra-Verified Worms W.M.D (Win32 x86, base 0x00400000) Addresses & Offsets
// ============================================================================

#define ADDR_TEAMMAN_SINGLETON   (projectwmd::addr::Get().g_teamman)
#define ADDR_TURNSTATS_SINGLETON (projectwmd::addr::Get().g_turnstats)
#define ADDR_XOR_KEY             (projectwmd::addr::Get().g_xor_key)
#define ADDR_DROP_CRATE_CALLSITE (projectwmd::addr::Get().cs_drop_crate)
#define ADDR_DROP_CRATE_ORIG     (projectwmd::addr::Get().fn_drop_crate_orig)
#define ADDR_CRAFT_EN_CALL_MATCH (projectwmd::addr::Get().cs_craft_en_match)
#define ADDR_CRAFT_EN_CALL_UI    (projectwmd::addr::Get().cs_craft_en_ui)
#define ADDR_CRAFT_EN_ORIG       (projectwmd::addr::Get().fn_craft_en_orig)
#define ADDR_MATCH_CRAFT_ORIG    (projectwmd::addr::Get().fn_match_craft_orig)

// TeamLogic layout (verified via TeamLogic ctor 0x0070E040 & AddAmmo 0x0070E480):
//   TeamLogic + 0x6C : TeamData[6] (0x698 bytes on GOG; Steam stride auto-detected from fn_read_teamdata)
//   TeamLogic + 0x291C : uint8_t ammoDirty[6][0x84]
constexpr size_t OFF_TM_TEAMDATA       = 0x6C;
constexpr size_t kDefaultTeamDataBytes = 0x698;
constexpr size_t kMaxTeamDataBytes     = 0x1000;
constexpr int    kMaxTeams             = 6;
constexpr int    kEquipCount           = 0x84; // 132 weapons
constexpr size_t OFF_TD_WORM_CNT       = 0x04; // uint32_t wormCount
constexpr size_t OFF_TD_ALIVE_ARR      = 0xC8; // uint8_t wormAlive[8]
constexpr size_t OFF_TD_SURRENDER      = 0x15C; // uint8_t bSurrendered
constexpr size_t OFF_TD_AMMO_ARR       = 0x15D; // uint8_t ammo[0x84] (0xFF = infinite)
constexpr size_t OFF_TD_DELAY_ARR      = 0x1E1; // uint8_t delay[0x84] (0 = ready)
constexpr size_t OFF_TM_DIRTY_BASE     = 0x291C; // TeamLogic + 0x291C + team*0x84 + equipId

// Verified g_EquipTable weapon IDs:
constexpr int WEP_BAZOOKA       = 0;
constexpr int WEP_GRENADE       = 1;
constexpr int WEP_CLUSTER_BOMB  = 2;
constexpr int WEP_BANANA_BOMB   = 3;
constexpr int WEP_HOLY_HAND     = 4;
constexpr int WEP_SHOTGUN       = 5;
constexpr int WEP_FIRE_PUNCH    = 10;
constexpr int WEP_BASEBALL_BAT  = 11;
constexpr int WEP_PROD          = 12;
constexpr int WEP_PARACHUTE   = 8;
constexpr int WEP_GIRDER      = 14;
constexpr int WEP_DYNAMITE    = 15;
constexpr int WEP_SHEEP       = 17;
constexpr int WEP_HOMING      = 22;
constexpr int WEP_NINJA_ROPE    = 25;
constexpr int WEP_TELEPORT      = 27;
constexpr int WEP_SKIP_GO     = 29;
constexpr int WEP_NOTHING       = 39;
constexpr int WEP_CRAFTED_START = 56;
constexpr int WEP_VEHICLE_START = 120;

constexpr int kMainState_InitTurn = 4;
constexpr int kMainState_InTurn   = 10;

// Curated Russian Roulette pools (excludes SkipGo=29, WormSelect=28/63, and internal sub-projectiles/fragments)
constexpr int kRrNormalWeapons[] = {
    0, 1, 2, 3, 4, 5, 6, 9, 10, 11, 12, 15, 16, 17, 18, 19,
    20, 21, 22, 23, 24, 30, 31, 32, 33, 34, 35, 36, 37, 38
};
constexpr int kRrNormalUtilities[] = {
    7, 8, 13, 14, 25, 26, 27
};
constexpr int kRrCraftedWeapons[] = {
    56, 58, 59, 60, 61, 65, 67, 68, 69, 70, 71, 72, 73, 74, 75, 76,
    77, 79, 80, 82, 83, 86, 87, 88, 89, 90, 91, 92, 93, 95, 98, 99,
    100, 101, 102, 106, 107, 109, 110, 111, 115, 119, 120, 121
};
constexpr int kRrCraftedUtilities[] = {
    57, 64, 66, 78, 84, 85, 94, 97, 104, 105
};

using OrigDropCrateFn = void (__fastcall*)(void* crateMan, void* edx);
using OrigGetCraftEnFn = uint8_t (__fastcall*)(void* scheme, void* edx);
using OrigMatchCraftFn = uint8_t (__cdecl*)();
using OrigShouldReplayFn = uint8_t (__thiscall*)(void* replayMan, int param2);

const ModRegistry*  g_mods  = nullptr;
ModeRegistry*       g_modes = nullptr;
LogFn               g_log   = nullptr;
ShowToastFn         g_toast = nullptr;

// Gun Game match runtime state
bool     g_inMatch          = false;
bool     g_victoryTriggered = false;
int      g_teamTier[kMaxTeams]  = {};
int      g_prevAlive[kMaxTeams] = {};
int      g_ggPrevMainState  = -1;
int      g_ggLastToastTurnTeam = -1;
bool     g_ggTurnToastShown = false;
uint32_t g_tickCounter      = 0;

// Russian Roulette match runtime state
bool     g_rrInMatch            = false;
int      g_rrPrevMainState      = -1;
int      g_rrActiveTeam         = -1;
int      g_rrRolledIds[4]       = { -1, -1, -1, -1 };
bool     g_rrIsWeapon[4]        = {};
int      g_rrRolledCount        = 0;
bool     g_rrWeaponUsedThisTurn = false;
bool     g_rrRolledThisTurn     = false;
int      g_rrTurnCount          = 0;
uint32_t g_rrTickCounter        = 0;

// Monarch match runtime state
bool     g_monInMatch         = false;
void*    g_monLastTeamMan     = nullptr;
int      g_monPrevMainState   = -1;
bool     g_monActiveTurnIsVip = false;
float    g_monCachedScale     = 1.6f;
uint32_t g_monTickCounter     = 0;

// Final Kill Replay state (shared across all Wild Modes)
void*    g_replayLastTeamMan        = nullptr;
bool     g_replayMatchHadMultiTeams = false;
bool     g_replayFinalTriggered     = false;

// Hot Potato match runtime state
bool     g_hpInMatch           = false;
void*    g_hpLastTeamMan       = nullptr;
int      g_hpPrevMainState     = -1;
void*    g_hpCarrierWorm       = nullptr;
uint32_t g_hpCarrierHandle     = 0xFFFFFFFFu;
int      g_hpCarrierTeam       = -1;
int      g_hpTurnsLeft         = 0;
uint32_t g_hpPassCooldownTicks = 0;
bool     g_hpTurnCounted       = false;
uint32_t g_hpTickCounter       = 0;
bool     g_hpPendingDeathArmed = false;
float    g_hpPendingDeathX     = 0.0f;
float    g_hpPendingDeathY     = 0.0f;
int      g_hpPendingBlastPower = 1;

struct HotPotatoConfig {
    int  fuseTurns   = 3; // 2, 3, 4, or 0 = random 2..4
    int  blastPower  = 1; // 0=Standard(Grenade), 1=Heavy(Dynamite), 2=Fatal(HolyHand+1HP)
    bool passByTouch = true;
};
void*    g_monWorm[kMaxTeams] = {};
bool     g_monLost[kMaxTeams] = {};
bool     g_monInVipTurn[kMaxTeams] = {};
int      g_monVipTurnCount[kMaxTeams] = {};
int      g_monActiveTeam      = -1;
uint8_t  g_monSavedAmmo[kMaxTeams][kEquipCount]  = {};
uint8_t  g_monSavedDelay[kMaxTeams][kEquipCount] = {};
uint8_t  g_monSavedCraft[kMaxTeams][6 * 8]       = {};

struct MonarchConfig {
    int   hp    = 300;
    float scale = 1.6f;
};

struct GunGameConfig {
    int  ladderLen       = 8;
    int  ladder[32]      = {};
    bool mobilityKit     = true;
    bool tierHeal        = true;
    bool demotion        = true;
    bool disableCrates   = true;
    bool disableCrafting = true;
};

struct RussianRouletteConfig {
    bool includeCrafted   = true;
    bool includeUtilities = true;
    bool doubleChoice     = true;
    bool jackpotTurns     = true;
    bool alwaysParachute  = true;
    bool disableCrates    = true;
};

bool IsBoolEnabled(const std::string& val) {
    return val != "false" && val != "FALSE" && val != "OFF" && val != "Off" && val != "off" && val != "0";
}

void ShowWildToast(const char* msg) {
    if (!g_toast || !msg) return;
    if (g_mods) {
        const int n = g_mods->Count();
        for (int i = 0; i < n; ++i) {
            const ModEntry* e = g_mods->Get(i);
            if (e && e->id == "wild_modes") {
                if (!IsBoolEnabled(e->GetSettingValue("wild_toasts"))) return;
                break;
            }
        }
    }
    g_toast(msg, true);
}

bool IsGunGameActive() {
    if (projectwmd::core_qol::IsOnlineSafeMode() || projectwmd::core_qol::IsSoloSandboxActive()) return false;
    return g_modes && g_modes->GetActiveModeId() == "gun_game";
}

bool IsRussianRouletteActive() {
    if (projectwmd::core_qol::IsOnlineSafeMode() || projectwmd::core_qol::IsSoloSandboxActive()) return false;
    return g_modes && g_modes->GetActiveModeId() == "russian_roulette";
}

bool IsMonarchActive() {
    if (projectwmd::core_qol::IsOnlineSafeMode() || projectwmd::core_qol::IsSoloSandboxActive()) return false;
    return g_modes && g_modes->GetActiveModeId() == "monarch";
}

bool IsHotPotatoActive() {
    if (projectwmd::core_qol::IsOnlineSafeMode() || projectwmd::core_qol::IsSoloSandboxActive()) return false;
    return g_modes && g_modes->GetActiveModeId() == "hot_potato";
}

bool IsAnyWildModeActive() {
    return IsGunGameActive() || IsRussianRouletteActive() || IsMonarchActive() || IsHotPotatoActive();
}

HotPotatoConfig ReadHotPotatoConfig() {
    HotPotatoConfig cfg{};
    if (g_mods) {
        const int n = g_mods->Count();
        for (int i = 0; i < n; ++i) {
            const ModEntry* e = g_mods->Get(i);
            if (e && e->id == "wild_modes") {
                const std::string ft = e->GetSettingValue("hp_fuse_turns");
                if (ft == "2") cfg.fuseTurns = 2;
                else if (ft == "4") cfg.fuseTurns = 4;
                else if (ft == "Random (2-4)") cfg.fuseTurns = 0;
                else cfg.fuseTurns = 3;

                const std::string bp = e->GetSettingValue("hp_blast_damage");
                if (bp == "Standard") cfg.blastPower = 0;
                else if (bp == "Fatal") cfg.blastPower = 2;
                else cfg.blastPower = 1;

                const std::string pt = e->GetSettingValue("hp_pass_touch");
                cfg.passByTouch = pt.empty() ? true : IsBoolEnabled(pt);
                break;
            }
        }
    }
    return cfg;
}

bool ReadFinalKillReplayEnabled() {
    if (!g_mods) return true;
    const int n = g_mods->Count();
    for (int i = 0; i < n; ++i) {
        const ModEntry* e = g_mods->Get(i);
        if (e && e->id == "wild_modes") {
            const std::string v = e->GetSettingValue("final_kill_replay");
            if (v.empty()) return true;
            return IsBoolEnabled(v);
        }
    }
    return true;
}

MonarchConfig ReadMonarchConfig() {
    MonarchConfig cfg{};
    if (g_mods) {
        const int n = g_mods->Count();
        for (int i = 0; i < n; ++i) {
            const ModEntry* e = g_mods->Get(i);
            if (e && e->id == "wild_modes") {
                const std::string hpStr = e->GetSettingValue("monarch_hp");
                if (hpStr == "200") cfg.hp = 200;
                else if (hpStr == "250") cfg.hp = 250;
                else if (hpStr == "500") cfg.hp = 500;
                else cfg.hp = 300;

                const std::string scStr = e->GetSettingValue("monarch_scale");
                if (scStr == "1.3x") cfg.scale = 1.3f;
                else if (scStr == "1.8x") cfg.scale = 1.8f;
                else cfg.scale = 1.6f;
                break;
            }
        }
    }
    return cfg;
}

RussianRouletteConfig ReadRussianRouletteConfig() {
    RussianRouletteConfig cfg{};
    if (g_mods) {
        const int n = g_mods->Count();
        for (int i = 0; i < n; ++i) {
            const ModEntry* e = g_mods->Get(i);
            if (e && e->id == "wild_modes") {
                cfg.includeCrafted   = IsBoolEnabled(e->GetSettingValue("rr_include_crafted"));
                cfg.includeUtilities = IsBoolEnabled(e->GetSettingValue("rr_include_utilities"));
                const std::string dbl = e->GetSettingValue("rr_double_choice");
                cfg.doubleChoice     = dbl.empty() ? true : IsBoolEnabled(dbl);
                const std::string jp = e->GetSettingValue("rr_jackpot_turns");
                cfg.jackpotTurns     = jp.empty() ? true : IsBoolEnabled(jp);
                const std::string para = e->GetSettingValue("rr_parachute");
                cfg.alwaysParachute  = para.empty() ? true : IsBoolEnabled(para);
                cfg.disableCrates    = IsBoolEnabled(e->GetSettingValue("rr_disable_crates"));
                break;
            }
        }
    }
    return cfg;
}

GunGameConfig ReadGunGameConfig() {
    GunGameConfig cfg{};
    int finalWep = WEP_PROD;
    std::string ladderChoice = "Classic (8)";

    if (g_mods) {
        const int n = g_mods->Count();
        for (int i = 0; i < n; ++i) {
            const ModEntry* e = g_mods->Get(i);
            if (e && e->id == "wild_modes") {
                ladderChoice = e->GetSettingValue("gun_game_ladder");
                if (e->GetSettingValue("final_weapon") == "Fire Punch") {
                    finalWep = WEP_FIRE_PUNCH;
                }
                const std::string mob = e->GetSettingValue("gg_mobility_kit");
                cfg.mobilityKit     = mob.empty() ? true : IsBoolEnabled(mob);
                const std::string heal = e->GetSettingValue("gg_tier_heal");
                cfg.tierHeal        = heal.empty() ? true : IsBoolEnabled(heal);
                const std::string dem = e->GetSettingValue("gg_demotion");
                cfg.demotion        = dem.empty() ? true : IsBoolEnabled(dem);
                cfg.disableCrates   = IsBoolEnabled(e->GetSettingValue("disable_crates"));
                cfg.disableCrafting = IsBoolEnabled(e->GetSettingValue("disable_crafting"));
                break;
            }
        }
    }

    if (ladderChoice == "Quick (5)") {
        cfg.ladderLen = 5;
        cfg.ladder[0] = WEP_BAZOOKA;
        cfg.ladder[1] = WEP_GRENADE;
        cfg.ladder[2] = WEP_SHOTGUN;
        cfg.ladder[3] = WEP_BASEBALL_BAT;
        cfg.ladder[4] = finalWep;
    } else if (ladderChoice == "Extended (14)") {
        cfg.ladderLen = 14;
        cfg.ladder[0]  = WEP_BAZOOKA;
        cfg.ladder[1]  = WEP_HOMING;
        cfg.ladder[2]  = WEP_GRENADE;
        cfg.ladder[3]  = WEP_CLUSTER_BOMB;
        cfg.ladder[4]  = WEP_BANANA_BOMB;
        cfg.ladder[5]  = WEP_SHOTGUN;
        cfg.ladder[6]  = 6;  // Uzi
        cfg.ladder[7]  = 16; // Mine
        cfg.ladder[8]  = WEP_DYNAMITE;
        cfg.ladder[9]  = WEP_SHEEP;
        cfg.ladder[10] = 18; // Super Sheep
        cfg.ladder[11] = 20; // Air Strike
        cfg.ladder[12] = WEP_BASEBALL_BAT;
        cfg.ladder[13] = finalWep;
    } else if (ladderChoice == "Full Arsenal (26)" || ladderChoice == "Full (10)") {
        cfg.ladderLen = 26;
        cfg.ladder[0]  = WEP_BAZOOKA;
        cfg.ladder[1]  = WEP_HOMING;
        cfg.ladder[2]  = WEP_GRENADE;
        cfg.ladder[3]  = WEP_CLUSTER_BOMB;
        cfg.ladder[4]  = WEP_BANANA_BOMB;
        cfg.ladder[5]  = WEP_HOLY_HAND;
        cfg.ladder[6]  = WEP_SHOTGUN;
        cfg.ladder[7]  = 6;  // Uzi
        cfg.ladder[8]  = 9;  // Sentry Gun
        cfg.ladder[9]  = 16; // Mine
        cfg.ladder[10] = WEP_DYNAMITE;
        cfg.ladder[11] = WEP_SHEEP;
        cfg.ladder[12] = 18; // Super Sheep
        cfg.ladder[13] = 30; // Sheep on a Rope
        cfg.ladder[14] = 19; // Old Lady
        cfg.ladder[15] = 20; // Air Strike
        cfg.ladder[16] = 21; // Bunker Buster
        cfg.ladder[17] = 31; // Carpet Bomb
        cfg.ladder[18] = 32; // Dodgy Phone Battery
        cfg.ladder[19] = 33; // Unwanted Present
        cfg.ladder[20] = 34; // OMG Strike
        cfg.ladder[21] = 35; // Drone
        cfg.ladder[22] = 36; // W1 Rocket
        cfg.ladder[23] = 23; // Concrete Donkey
        cfg.ladder[24] = WEP_BASEBALL_BAT;
        cfg.ladder[25] = finalWep;
    } else {
        // Classic (8)
        cfg.ladderLen = 8;
        cfg.ladder[0] = WEP_BAZOOKA;
        cfg.ladder[1] = WEP_GRENADE;
        cfg.ladder[2] = WEP_SHOTGUN;
        cfg.ladder[3] = WEP_CLUSTER_BOMB;
        cfg.ladder[4] = WEP_DYNAMITE;
        cfg.ladder[5] = WEP_SHEEP;
        cfg.ladder[6] = WEP_BASEBALL_BAT;
        cfg.ladder[7] = finalWep;
    }
    return cfg;
}

const char* WeaponNameForLog(int id) {
    switch (id) {
        case 0:   return "Bazooka";
        case 1:   return "Grenade";
        case 2:   return "Cluster Bomb";
        case 3:   return "Banana Bomb";
        case 4:   return "Holy Hand Grenade";
        case 5:   return "Shotgun";
        case 6:   return "Uzi";
        case 7:   return "Jet Pack";
        case 8:   return "Parachute";
        case 9:   return "Sentry Gun";
        case 10:  return "Fire Punch";
        case 11:  return "Baseball Bat";
        case 12:  return "Prod";
        case 13:  return "Electromagnet";
        case 14:  return "Girder";
        case 15:  return "Dynamite";
        case 16:  return "Mine";
        case 17:  return "Sheep";
        case 18:  return "Super Sheep";
        case 19:  return "Old Lady";
        case 20:  return "Air Strike";
        case 21:  return "Bunker Buster";
        case 22:  return "Homing Missile";
        case 23:  return "Concrete Donkey";
        case 24:  return "Armageddon";
        case 25:  return "Ninja Rope";
        case 26:  return "Blow Torch";
        case 27:  return "Teleport";
        case 29:  return "Skip Go";
        case 30:  return "Sheep on a Rope";
        case 31:  return "Carpet Bomb";
        case 32:  return "Dodgy Phone Battery";
        case 33:  return "Unwanted Present";
        case 34:  return "OMG Strike";
        case 35:  return "Drone";
        case 36:  return "W1 Rocket";
        case 37:  return "Tasty Worm Lick";
        case 38:  return "Worm Stinger";
        case 56:  return "Furious Prod";
        case 57:  return "Combat Parachute";
        case 58:  return "Minigun";
        case 59:  return "Bazooka Pie";
        case 60:  return "Gas Grenade";
        case 61:  return "Cluster Bomb Mk2";
        case 64:  return "Jet Pack Drop Tank";
        case 65:  return "Mega Punch";
        case 66:  return "Full Blow Torch";
        case 67:  return "Alloy Baseball Bat";
        case 68:  return "Triple Barrel Shotgun";
        case 69:  return "Demon Strike";
        case 70:  return "Poisoned Dynamite";
        case 71:  return "Barbecued Sheep";
        case 72:  return "Homing Clustile";
        case 73:  return "Angry Donkey";
        case 74:  return "Super Flatulence Sheep";
        case 75:  return "Triple Bunker Buster";
        case 76:  return "Stinking Carpet Bomb";
        case 77:  return "Charged Dodgy Phone Battery";
        case 78:  return "Ninja Rope Pro";
        case 79:  return "Sheep on a Long Rope";
        case 80:  return "Super Banana Bomb";
        case 82:  return "Holy Mine Grenade";
        case 83:  return "Tank Mine";
        case 84:  return "Industrial Electromagnet";
        case 85:  return "Safe Teleport";
        case 86:  return "Agile Old Lady";
        case 87:  return "Wormageddon";
        case 88:  return "Really Unwanted Present";
        case 89:  return "OMGLOL Strike";
        case 90:  return "Sticky Grenade";
        case 91:  return "Mine Strike";
        case 92:  return "Double Prod";
        case 93:  return "Laser Uzi";
        case 94:  return "Balloon";
        case 95:  return "Delayed Cluster Bomb";
        case 97:  return "Ninja Rope Easy";
        case 98:  return "Sentry Gun Lite";
        case 99:  return "Flaming Baseball Bat";
        case 100: return "Laser Sighted Shotgun";
        case 101: return "Mega Bunker Buster";
        case 102: return "Electric Sheep";
        case 104: return "Tunnel Kit";
        case 105: return "Girder Girth";
        case 106: return "TF2 Sentry Gun";
        case 107: return "Ming Vase";
        case 109: return "Sheep Launcher";
        case 110: return "Kamikaze";
        case 111: return "Minions";
        case 115: return "Freedom Strike";
        case 119: return "Turkey Bomb";
        case 120: return "Goat on a Rope";
        case 121: return "Magnetic Drone";
        default:  return "Weapon";
    }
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
    if (g_log) {
        g_log("[WildModes][GunGame] TeamData stride=0x%X (fn_read_teamdata=0x%08lX)",
              static_cast<unsigned>(s_stride), static_cast<unsigned long>(fn));
    }
    return s_stride;
}

size_t GetDirtyArrayOffset() {
    const size_t stride = GetTeamDataStride();
    const ptrdiff_t delta = static_cast<ptrdiff_t>(stride) - static_cast<ptrdiff_t>(kDefaultTeamDataBytes);
    return static_cast<size_t>(static_cast<ptrdiff_t>(OFF_TM_DIRTY_BASE) + 6 * delta);
}

void ReadTeamData(void* teamMan, int teamIdx, uint8_t outBuf[kMaxTeamDataBytes]) {
    const size_t stride = GetTeamDataStride();
    const size_t dwordsCnt = stride / 4;
    const uint32_t key = *reinterpret_cast<const uint32_t*>(ADDR_XOR_KEY);
    const auto* src = static_cast<const uint8_t*>(teamMan) + OFF_TM_TEAMDATA + static_cast<size_t>(teamIdx) * stride;
    std::memcpy(outBuf, src, stride);
    auto* dwords = reinterpret_cast<uint32_t*>(outBuf);
    for (size_t i = 0; i < dwordsCnt; ++i) {
        dwords[i] ^= key;
    }
}

void WriteTeamData(void* teamMan, int teamIdx, const uint8_t inBuf[kMaxTeamDataBytes]) {
    const size_t stride = GetTeamDataStride();
    const size_t dwordsCnt = stride / 4;
    const uint32_t key = *reinterpret_cast<const uint32_t*>(ADDR_XOR_KEY);
    uint8_t tmp[kMaxTeamDataBytes];
    std::memcpy(tmp, inBuf, stride);
    auto* dwords = reinterpret_cast<uint32_t*>(tmp);
    for (size_t i = 0; i < dwordsCnt; ++i) {
        dwords[i] ^= key;
    }
    auto* dst = static_cast<uint8_t*>(teamMan) + OFF_TM_TEAMDATA + static_cast<size_t>(teamIdx) * stride;
    std::memcpy(dst, tmp, stride);
}

int CountAliveWorms(const uint8_t td[kMaxTeamDataBytes]) {
    if (td[OFF_TD_SURRENDER] != 0) return 0;
    uint32_t wormCnt = 0;
    std::memcpy(&wormCnt, td + OFF_TD_WORM_CNT, sizeof(uint32_t));
    if (wormCnt == 0 || wormCnt > 8) return 0;
    int alive = 0;
    for (uint32_t w = 0; w < wormCnt; ++w) {
        if (td[OFF_TD_ALIVE_ARR + w] != 0) ++alive;
    }
    return alive;
}

void EnforceTeamGunGameInventory(void* teamMan, int teamIdx, int allowedWeaponId, bool mobilityKit) {
    uint8_t td[kMaxTeamDataBytes];
    ReadTeamData(teamMan, teamIdx, td);

    bool changed = false;
    for (int id = 0; id < WEP_VEHICLE_START; ++id) {
        uint8_t wantAmmo = 0x00u;
        if (id == allowedWeaponId || id == WEP_SKIP_GO) {
            wantAmmo = 0xFFu;
        } else if (mobilityKit && (id == WEP_PARACHUTE || id == WEP_NINJA_ROPE)) {
            wantAmmo = 0xFFu;
        }
        if (td[OFF_TD_AMMO_ARR + id] != wantAmmo) {
            td[OFF_TD_AMMO_ARR + id] = wantAmmo;
            changed = true;
        }
        if (td[OFF_TD_DELAY_ARR + id] != 0u) {
            td[OFF_TD_DELAY_ARR + id] = 0u;
            changed = true;
        }
    }

    if (changed) {
        WriteTeamData(teamMan, teamIdx, td);
        auto* dirtyBase = static_cast<uint8_t*>(teamMan) + GetDirtyArrayOffset() + static_cast<size_t>(teamIdx) * kEquipCount;
        std::memset(dirtyBase, 1, kEquipCount);
    }
}

void ResetRussianRouletteRolls() {
    for (int i = 0; i < 4; ++i) {
        g_rrRolledIds[i] = -1;
        g_rrIsWeapon[i] = false;
    }
    g_rrRolledCount = 0;
    g_rrWeaponUsedThisTurn = false;
}

bool HasRolledId(int id) {
    for (int i = 0; i < g_rrRolledCount; ++i) {
        if (g_rrRolledIds[i] == id) return true;
    }
    return false;
}

int MysteryWeaponWeight(int id) {
    // Ultra-heavy game-changers: rare (weight 1 vs standard 6)
    switch (id) {
        case 23: // Concrete Donkey
        case 24: // Armageddon
        case 34: // OMG Strike
        case 69: // Demon Strike
        case 73: // Angry Donkey
        case 75: // Triple Bunker Buster
            return 1;
        // High-tier explosives/clusters: uncommon (weight 2 vs standard 6)
        case 3:  // Banana Bomb
        case 4:  // Holy Hand Grenade
        case 31: // Carpet Bomb
        case 61: // Cluster Bomb Mk2
        case 71: // Barbecued Sheep
        case 72: // Homing Clustile
        case 74: // Super Flatulence Sheep
        case 76: // Stinking Carpet Bomb
            return 2;
        default:
            return 6;
    }
}

void RollRussianRouletteTurn(const RussianRouletteConfig& cfg, bool& outIsJackpot) {
    ResetRussianRouletteRolls();
    outIsJackpot = false;

    static std::mt19937 s_rng(std::random_device{}());

    int numWeapons = cfg.doubleChoice ? 2 : 1;
    // Never trigger Jackpot during the opening turns of a match (turns 1..4)
    if (cfg.jackpotTurns && g_rrTurnCount > 4 && (s_rng() % 100u) < 15u) {
        outIsJackpot = true;
        numWeapons = 3;
    }

    std::vector<int> wepPool;
    wepPool.reserve(400);
    for (int id : kRrNormalWeapons) {
        const int w = MysteryWeaponWeight(id);
        for (int k = 0; k < w; ++k) wepPool.push_back(id);
    }
    if (cfg.includeCrafted) {
        for (int id : kRrCraftedWeapons) {
            const int w = MysteryWeaponWeight(id);
            for (int k = 0; k < w; ++k) wepPool.push_back(id);
        }
    }

    if (outIsJackpot) {
        static constexpr int kJackpotHeavy[] = { 3, 4, 23, 24, 34, 69, 73, 75 };
        std::vector<int> heavyPool;
        for (int id : kJackpotHeavy) {
            if (id < WEP_CRAFTED_START || cfg.includeCrafted) heavyPool.push_back(id);
        }
        if (!heavyPool.empty()) {
            std::uniform_int_distribution<size_t> dist(0, heavyPool.size() - 1);
            g_rrRolledIds[g_rrRolledCount] = heavyPool[dist(s_rng)];
            g_rrIsWeapon[g_rrRolledCount] = true;
            ++g_rrRolledCount;
        }
    }

    while (g_rrRolledCount < numWeapons && !wepPool.empty()) {
        std::uniform_int_distribution<size_t> dist(0, wepPool.size() - 1);
        int pick = wepPool[dist(s_rng)];
        if (HasRolledId(pick) && wepPool.size() > static_cast<size_t>(g_rrRolledCount)) {
            continue;
        }
        g_rrRolledIds[g_rrRolledCount] = pick;
        g_rrIsWeapon[g_rrRolledCount] = true;
        ++g_rrRolledCount;
    }

    if (cfg.includeUtilities && g_rrRolledCount < 4) {
        std::vector<int> utilPool;
        for (int id : kRrNormalUtilities) {
            if (cfg.alwaysParachute && id == WEP_PARACHUTE) continue;
            utilPool.push_back(id);
        }
        if (cfg.includeCrafted) {
            for (int id : kRrCraftedUtilities) utilPool.push_back(id);
        }
        if (!utilPool.empty()) {
            std::uniform_int_distribution<size_t> dist(0, utilPool.size() - 1);
            g_rrRolledIds[g_rrRolledCount] = utilPool[dist(s_rng)];
            g_rrIsWeapon[g_rrRolledCount] = false;
            ++g_rrRolledCount;
        }
    }
}

void EnforceRussianRouletteTeam(void* teamMan, int teamIdx, bool isTurnOwner, bool preserveRolledAmmo, bool alwaysParachute) {
    const size_t stride = GetTeamDataStride();
    const size_t ingOff = (stride > kDefaultTeamDataBytes) ? 0x26Cu : 0x268u;
    const size_t craftOff = (stride > kDefaultTeamDataBytes) ? 0x27Cu : 0x278u;

    uint8_t td[kMaxTeamDataBytes];
    ReadTeamData(teamMan, teamIdx, td);

    bool changed = false;
    if (isTurnOwner && preserveRolledAmmo && !g_rrWeaponUsedThisTurn) {
        for (int i = 0; i < g_rrRolledCount; ++i) {
            if (g_rrIsWeapon[i] && g_rrRolledIds[i] >= 0 && td[OFF_TD_AMMO_ARR + g_rrRolledIds[i]] == 0u) {
                g_rrWeaponUsedThisTurn = true;
                break;
            }
        }
        if (g_rrWeaponUsedThisTurn) {
            for (int i = 0; i < g_rrRolledCount; ++i) {
                if (g_rrIsWeapon[i] && g_rrRolledIds[i] >= 0 && td[OFF_TD_AMMO_ARR + g_rrRolledIds[i]] != 0u) {
                    td[OFF_TD_AMMO_ARR + g_rrRolledIds[i]] = 0u;
                    changed = true;
                }
            }
        }
    }

    for (int id = 0; id < WEP_VEHICLE_START; ++id) {
        uint8_t wantAmmo = 0u;
        if (id == WEP_SKIP_GO || (alwaysParachute && id == WEP_PARACHUTE)) {
            wantAmmo = 0xFFu;
        } else if (isTurnOwner) {
            for (int i = 0; i < g_rrRolledCount; ++i) {
                if (g_rrRolledIds[i] == id) {
                    if (preserveRolledAmmo) {
                        wantAmmo = td[OFF_TD_AMMO_ARR + id];
                    } else {
                        wantAmmo = (g_rrIsWeapon[i] && g_rrWeaponUsedThisTurn) ? 0u : 1u;
                    }
                    break;
                }
            }
        }
        if (td[OFF_TD_AMMO_ARR + id] != wantAmmo) {
            td[OFF_TD_AMMO_ARR + id] = wantAmmo;
            changed = true;
        }
        if (td[OFF_TD_DELAY_ARR + id] != 0u) {
            td[OFF_TD_DELAY_ARR + id] = 0u;
            changed = true;
        }
    }

    // Keep crafting ingredients at 0 so crafting can never be triggered
    for (int i = 0; i < 4; ++i) {
        uint32_t curIng = 0;
        std::memcpy(&curIng, td + ingOff + static_cast<size_t>(i) * 4, sizeof(uint32_t));
        if (curIng != 0u) {
            const uint32_t zero = 0u;
            std::memcpy(td + ingOff + static_cast<size_t>(i) * 4, &zero, sizeof(uint32_t));
            changed = true;
        }
    }

    // Populate craftSlots[0..5] with any rolled crafted items that still have ammo
    int32_t craftSlotEquips[6] = { WEP_NOTHING, WEP_NOTHING, WEP_NOTHING, WEP_NOTHING, WEP_NOTHING, WEP_NOTHING };
    int slotIdx = 0;
    if (isTurnOwner) {
        for (int i = 0; i < g_rrRolledCount && slotIdx < 6; ++i) {
            const int id = g_rrRolledIds[i];
            if (id >= WEP_CRAFTED_START && (!preserveRolledAmmo || td[OFF_TD_AMMO_ARR + id] > 0u)) {
                craftSlotEquips[slotIdx++] = id;
            }
        }
    }
    for (int s = 0; s < 6; ++s) {
        const int32_t wantEquip = craftSlotEquips[s];
        const uint8_t wantReady = (wantEquip != WEP_NOTHING) ? 1u : 0u;
        int32_t curEquip = WEP_NOTHING;
        std::memcpy(&curEquip, td + craftOff + static_cast<size_t>(s) * 8, sizeof(int32_t));
        const uint8_t curReady = td[craftOff + static_cast<size_t>(s) * 8 + 4];
        if (curEquip != wantEquip || curReady != wantReady) {
            std::memcpy(td + craftOff + static_cast<size_t>(s) * 8, &wantEquip, sizeof(int32_t));
            td[craftOff + static_cast<size_t>(s) * 8 + 4] = wantReady;
            changed = true;
        }
    }

    if (changed) {
        WriteTeamData(teamMan, teamIdx, td);
        auto* dirtyBase = static_cast<uint8_t*>(teamMan) + GetDirtyArrayOffset() + static_cast<size_t>(teamIdx) * kEquipCount;
        std::memset(dirtyBase, 1, kEquipCount);
    }
}

void TickRussianRoulette(int mainState) {
    if (!ADDR_TEAMMAN_SINGLETON || !ADDR_TURNSTATS_SINGLETON || !ADDR_XOR_KEY) {
        g_rrInMatch = false;
        return;
    }

    void* teamMan   = *reinterpret_cast<void* const*>(ADDR_TEAMMAN_SINGLETON);
    void* turnStats = *reinterpret_cast<void* const*>(ADDR_TURNSTATS_SINGLETON);
    if (!teamMan || !turnStats) {
        g_rrInMatch = false;
        g_rrPrevMainState = -1;
        ResetRussianRouletteRolls();
        g_rrRolledThisTurn = false;
        return;
    }

    if (mainState == 17 || mainState == 18 || mainState < 4) {
        return;
    }

    ++g_rrTickCounter;
    const RussianRouletteConfig cfg = ReadRussianRouletteConfig();

    int alive[kMaxTeams] = {};
    int teamsWithAlive = 0;
    for (int t = 0; t < kMaxTeams; ++t) {
        uint8_t td[kMaxTeamDataBytes];
        ReadTeamData(teamMan, t, td);
        alive[t] = CountAliveWorms(td);
        if (alive[t] > 0) ++teamsWithAlive;
    }

    if (!g_rrInMatch) {
        if (teamsWithAlive >= 2) {
            g_rrInMatch = true;
            g_rrPrevMainState = mainState;
            g_rrActiveTeam = -1;
            g_rrTurnCount = 0;
            ResetRussianRouletteRolls();
            g_rrRolledThisTurn = false;
            for (int t = 0; t < kMaxTeams; ++t) {
                if (alive[t] > 0) {
                    EnforceRussianRouletteTeam(teamMan, t, false, false, cfg.alwaysParachute);
                }
            }
            if (g_log) {
                g_log("[WildModes][RussianRoulette] Match started! (teams=%d crafted=%d utilities=%d double=%d jackpot=%d para=%d)",
                      teamsWithAlive, cfg.includeCrafted, cfg.includeUtilities, cfg.doubleChoice, cfg.jackpotTurns, cfg.alwaysParachute);
            }
        }
        return;
    }

    if (teamsWithAlive <= 1) {
        g_rrInMatch = false;
        ResetRussianRouletteRolls();
        g_rrRolledThisTurn = false;
        return;
    }

    int32_t activeTeam = -1;
    std::memcpy(&activeTeam, static_cast<const uint8_t*>(turnStats) + 0x40, sizeof(int32_t));

    // Roll a new random 1-ammo weapon set on each turn start (InitTurn=4, or InTurn=10 fallback if InitTurn wasn't seen)
    const bool enteredInitTurn = (mainState == kMainState_InitTurn && g_rrPrevMainState != kMainState_InitTurn);
    const bool enteredInTurnWithoutRoll = (mainState == kMainState_InTurn && g_rrPrevMainState != kMainState_InTurn && !g_rrRolledThisTurn);
    if (mainState == 11 || mainState == 12 || mainState == 14) {
        g_rrRolledThisTurn = false;
    }
    g_rrPrevMainState = mainState;

    if ((enteredInitTurn || enteredInTurnWithoutRoll) && activeTeam >= 0 && activeTeam < kMaxTeams && alive[activeTeam] > 0) {
        g_rrActiveTeam = activeTeam;
        ++g_rrTurnCount;
        bool isJackpot = false;
        RollRussianRouletteTurn(cfg, isJackpot);
        g_rrRolledThisTurn = true;

        for (int t = 0; t < kMaxTeams; ++t) {
            if (alive[t] > 0) {
                EnforceRussianRouletteTeam(teamMan, t, t == activeTeam, false, cfg.alwaysParachute);
            }
        }

        if (g_log) {
            g_log("[WildModes][RussianRoulette] Team %d rolled %d items (jackpot=%d): [%d, %d, %d, %d]",
                  activeTeam, g_rrRolledCount, isJackpot ? 1 : 0,
                  g_rrRolledIds[0], g_rrRolledIds[1], g_rrRolledIds[2], g_rrRolledIds[3]);
        }
        if (g_toast && g_rrRolledCount > 0) {
            char msg[192];
            if (isJackpot) {
                std::snprintf(msg, sizeof(msg), "JACKPOT! %s / %s / %s",
                              WeaponNameForLog(g_rrRolledIds[0]),
                              WeaponNameForLog(g_rrRolledIds[1]),
                              WeaponNameForLog(g_rrRolledIds[2]));
            } else if (g_rrRolledCount >= 2 && g_rrIsWeapon[1]) {
                std::snprintf(msg, sizeof(msg), "Mystery: %s or %s",
                              WeaponNameForLog(g_rrRolledIds[0]),
                              WeaponNameForLog(g_rrRolledIds[1]));
            } else {
                std::snprintf(msg, sizeof(msg), "Mystery: %s",
                              WeaponNameForLog(g_rrRolledIds[0]));
            }
            ShowWildToast(msg);
        }
    } else if (g_rrRolledCount > 0 && g_rrActiveTeam >= 0 && g_rrActiveTeam < kMaxTeams && alive[g_rrActiveTeam] > 0) {
        if (!g_rrWeaponUsedThisTurn || (g_rrTickCounter % 15u) == 0u) {
            EnforceRussianRouletteTeam(teamMan, g_rrActiveTeam, true, true, cfg.alwaysParachute);
        }
        if ((g_rrTickCounter % 15u) == 0u) {
            for (int t = 0; t < kMaxTeams; ++t) {
                if (t != g_rrActiveTeam && alive[t] > 0) {
                    EnforceRussianRouletteTeam(teamMan, t, false, true, cfg.alwaysParachute);
                }
            }
        }
    }
}

void* GetCurrentWormPtr() {
    const auto& a = projectwmd::addr::Get();
    if (!a.g_wormman || !a.fn_wormman_get_current) return nullptr;
    void* wm = *reinterpret_cast<void* const*>(a.g_wormman);
    if (!wm) return nullptr;
    using GetCurFn = void* (__thiscall*)(void*, int);
    return reinterpret_cast<GetCurFn>(a.fn_wormman_get_current)(wm, -1);
}

int GetWormTeamIndex(void* worm) {
    if (!worm) return -1;
    auto* vtbl = *reinterpret_cast<void***>(worm);
    using GetTeamFn = int (__thiscall*)(void*);
    return reinterpret_cast<GetTeamFn>(vtbl[0xF8 / 4])(worm);
}

int GetWormHealth(void* worm) {
    if (!worm || !ADDR_XOR_KEY) return 0;
    const uint32_t key = *reinterpret_cast<const uint32_t*>(ADDR_XOR_KEY);
    uint32_t enc = 0;
    std::memcpy(&enc, static_cast<const uint8_t*>(worm) + 0x44, sizeof(uint32_t));
    return static_cast<int>(enc ^ key);
}

void SetWormHealth(void* worm, int hp) {
    if (!worm || !ADDR_XOR_KEY) return;
    const uint32_t key = *reinterpret_cast<const uint32_t*>(ADDR_XOR_KEY);
    const uint32_t enc = static_cast<uint32_t>(hp) ^ key;
    std::memcpy(static_cast<uint8_t*>(worm) + 0x44, &enc, sizeof(uint32_t));
}

void SetWormScale(void* worm, float scale, uint8_t force) {
    const auto& a = projectwmd::addr::Get();
    if (!worm || !a.fn_xgraph_set_scale) return;
    void* poser = *reinterpret_cast<void* const*>(static_cast<const uint8_t*>(worm) + 0x20B0);
    if (!poser) return;
    void* sgNode = *reinterpret_cast<void* const*>(static_cast<const uint8_t*>(poser) + 0x40);
    if (!sgNode) return;
    // Preserve sign of scale.x because Worms W.M.D uses negative scale.x for left-facing worms!
    float curScaleX = 1.0f;
    std::memcpy(&curScaleX, static_cast<const uint8_t*>(sgNode) + 0x4C, sizeof(float));
    const float signX = (curScaleX < 0.0f) ? -1.0f : 1.0f;
    const float vec3[3] = { signX * scale, scale, scale };
    using SetScaleFn = uint32_t (__stdcall*)(void* node, const float* v, uint8_t force);
    reinterpret_cast<SetScaleFn>(a.fn_xgraph_set_scale)(sgNode, vec3, force);
}

using OrigWormGfxFn = float (__stdcall*)(void* worm, float dt);

float __stdcall Hook_Worm_GraphicUpdate(void* worm, float dt) {
    const auto& a = projectwmd::addr::Get();
    auto orig = reinterpret_cast<OrigWormGfxFn>(a.fn_worm_gfx_orig);
    const float ret = orig ? orig(worm, dt) : 0.0f;
    if (g_monInMatch && worm) {
        for (int t = 0; t < kMaxTeams; ++t) {
            if (g_monWorm[t] == worm && !g_monLost[t]) {
                SetWormScale(worm, g_monCachedScale, 0u);
                break;
            }
        }
    }
    return ret;
}

void SnapshotTeamArsenal(void* teamMan, int teamIdx) {
    const size_t stride = GetTeamDataStride();
    const size_t craftOff = (stride > kDefaultTeamDataBytes) ? 0x27Cu : 0x278u;
    uint8_t td[kMaxTeamDataBytes];
    ReadTeamData(teamMan, teamIdx, td);
    std::memcpy(g_monSavedAmmo[teamIdx], td + OFF_TD_AMMO_ARR, kEquipCount);
    std::memcpy(g_monSavedDelay[teamIdx], td + OFF_TD_DELAY_ARR, kEquipCount);
    std::memcpy(g_monSavedCraft[teamIdx], td + craftOff, 6 * 8);
}

void RestoreTeamArsenal(void* teamMan, int teamIdx) {
    const size_t stride = GetTeamDataStride();
    const size_t craftOff = (stride > kDefaultTeamDataBytes) ? 0x27Cu : 0x278u;
    uint8_t td[kMaxTeamDataBytes];
    ReadTeamData(teamMan, teamIdx, td);
    std::memcpy(td + OFF_TD_AMMO_ARR, g_monSavedAmmo[teamIdx], kEquipCount);
    std::memcpy(td + OFF_TD_DELAY_ARR, g_monSavedDelay[teamIdx], kEquipCount);
    std::memcpy(td + craftOff, g_monSavedCraft[teamIdx], 6 * 8);
    WriteTeamData(teamMan, teamIdx, td);
    auto* dirtyBase = static_cast<uint8_t*>(teamMan) + GetDirtyArrayOffset() + static_cast<size_t>(teamIdx) * kEquipCount;
    std::memset(dirtyBase, 1, kEquipCount);
}

void EnforceMonarchLoadout(void* teamMan, int teamIdx, bool isTurnStart, bool teleportReady) {
    const size_t stride = GetTeamDataStride();
    const size_t craftOff = (stride > kDefaultTeamDataBytes) ? 0x27Cu : 0x278u;
    uint8_t td[kMaxTeamDataBytes];
    ReadTeamData(teamMan, teamIdx, td);

    bool changed = false;
    for (int id = 0; id < WEP_VEHICLE_START; ++id) {
        uint8_t wantAmmo = 0u;
        if (id == WEP_SKIP_GO || id == WEP_PARACHUTE) {
            wantAmmo = 0xFFu;
        } else if (id == WEP_GIRDER || id == WEP_PROD) {
            wantAmmo = isTurnStart ? 1u : td[OFF_TD_AMMO_ARR + id];
        } else if (id == WEP_TELEPORT) {
            wantAmmo = isTurnStart ? (teleportReady ? 1u : 0u) : td[OFF_TD_AMMO_ARR + id];
        }
        if (td[OFF_TD_AMMO_ARR + id] != wantAmmo) {
            td[OFF_TD_AMMO_ARR + id] = wantAmmo;
            changed = true;
        }
        if (td[OFF_TD_DELAY_ARR + id] != 0u) {
            td[OFF_TD_DELAY_ARR + id] = 0u;
            changed = true;
        }
    }
    for (int s = 0; s < 6; ++s) {
        const int32_t nothing = WEP_NOTHING;
        int32_t curEq = WEP_NOTHING;
        std::memcpy(&curEq, td + craftOff + static_cast<size_t>(s) * 8, sizeof(int32_t));
        if (curEq != nothing || td[craftOff + static_cast<size_t>(s) * 8 + 4] != 0u) {
            std::memcpy(td + craftOff + static_cast<size_t>(s) * 8, &nothing, sizeof(int32_t));
            td[craftOff + static_cast<size_t>(s) * 8 + 4] = 0u;
            changed = true;
        }
    }
    if (changed) {
        WriteTeamData(teamMan, teamIdx, td);
        auto* dirtyBase = static_cast<uint8_t*>(teamMan) + GetDirtyArrayOffset() + static_cast<size_t>(teamIdx) * kEquipCount;
        std::memset(dirtyBase, 1, kEquipCount);
    }
}

void ResetMonarchState() {
    g_monInMatch = false;
    g_monPrevMainState = -1;
    g_monActiveTurnIsVip = false;
    g_monActiveTeam = -1;
    g_monTickCounter = 0;
    for (int t = 0; t < kMaxTeams; ++t) {
        g_monWorm[t] = nullptr;
        g_monLost[t] = false;
        g_monInVipTurn[t] = false;
        g_monVipTurnCount[t] = 0;
    }
}

void TickMonarch(int mainState) {
    const auto& a = projectwmd::addr::Get();
    if (!ADDR_TEAMMAN_SINGLETON || !ADDR_TURNSTATS_SINGLETON || !ADDR_XOR_KEY || !a.g_wormman) {
        ResetMonarchState();
        g_monLastTeamMan = nullptr;
        return;
    }

    void* teamMan   = *reinterpret_cast<void* const*>(ADDR_TEAMMAN_SINGLETON);
    void* turnStats = *reinterpret_cast<void* const*>(ADDR_TURNSTATS_SINGLETON);
    void* wormMan   = *reinterpret_cast<void* const*>(a.g_wormman);
    if (!teamMan || !turnStats || !wormMan) {
        ResetMonarchState();
        g_monLastTeamMan = nullptr;
        return;
    }

    // Never run Monarch init/surrender logic during Replay1 (17), Replay2 (18), or pre-match init (<4)!
    // Replay restores pre-turn snapshots where dead Monarchs appear alive again.
    if (mainState == 17 || mainState == 18 || mainState < 4) {
        return;
    }

    ++g_monTickCounter;
    const MonarchConfig cfg = ReadMonarchConfig();
    g_monCachedScale = cfg.scale;

    int alive[kMaxTeams] = {};
    int teamsWithAlive = 0;
    uint8_t tdCache[kMaxTeams][kMaxTeamDataBytes];
    for (int t = 0; t < kMaxTeams; ++t) {
        ReadTeamData(teamMan, t, tdCache[t]);
        alive[t] = CountAliveWorms(tdCache[t]);
        if (alive[t] > 0) ++teamsWithAlive;
    }

    if (!g_monInMatch) {
        if (teamMan != g_monLastTeamMan && teamsWithAlive >= 2) {
            ResetMonarchState();
            g_monInMatch = true;
            g_monLastTeamMan = teamMan;
            g_monPrevMainState = mainState;

            // Find Worm 0 for each active team via WormMan
            uint32_t totalWorms = 0;
            std::memcpy(&totalWorms, static_cast<const uint8_t*>(wormMan) + 0x2C, sizeof(uint32_t));
            if (totalWorms > 48u) totalWorms = 48u;
            for (uint32_t i = 0; i < totalWorms; ++i) {
                void* w = *reinterpret_cast<void* const*>(static_cast<const uint8_t*>(wormMan) + 0x3C + i * 4);
                if (!w) continue;
                const int wt = GetWormTeamIndex(w);
                if (wt >= 0 && wt < kMaxTeams && alive[wt] > 0 && !g_monWorm[wt]) {
                    g_monWorm[wt] = w;
                    SetWormHealth(w, cfg.hp);
                    SetWormScale(w, cfg.scale, 1u);
                }
            }

            for (int t = 0; t < kMaxTeams; ++t) {
                if (alive[t] > 0) SnapshotTeamArsenal(teamMan, t);
            }

            if (g_log) {
                g_log("[WildModes][Monarch] Match started! (teams=%d hp=%d scale=%.2fx)",
                      teamsWithAlive, cfg.hp, cfg.scale);
            }
        }
        return;
    }

    if (teamsWithAlive <= 1) {
        ResetMonarchState();
        return;
    }

    // 1. Check instant defeat if any team's Monarch (Worm 0) died
    for (int t = 0; t < kMaxTeams; ++t) {
        if (g_monWorm[t] && !g_monLost[t] && tdCache[t][OFF_TD_SURRENDER] == 0u && tdCache[t][OFF_TD_ALIVE_ARR] == 0u) {
            g_monLost[t] = true;
            tdCache[t][OFF_TD_SURRENDER] = 1u;
            WriteTeamData(teamMan, t, tdCache[t]);
            if (g_log) {
                g_log("[WildModes][Monarch] Team %d Monarch eliminated -> instant defeat!", t);
            }
            if (g_toast) {
                char msg[96];
                std::snprintf(msg, sizeof(msg), "Monarch Eliminated! (Team %d)", t + 1);
                ShowWildToast(msg);
            }
        }
    }

    // 2. Monarch scale is enforced every frame right after Worm::GraphicUpdate (zero flicker)

    // 3. Enforce Monarch loadout (Girder, Prod, Parachute, Teleport 3T CD, Skip Go) on Monarch turns
    int32_t activeTeam = -1;
    std::memcpy(&activeTeam, static_cast<const uint8_t*>(turnStats) + 0x40, sizeof(int32_t));
    g_monActiveTeam = activeTeam;
    if (activeTeam >= 0 && activeTeam < kMaxTeams && alive[activeTeam] > 0) {
        void* curWorm = GetCurrentWormPtr();
        const bool isVip = (curWorm != nullptr && curWorm == g_monWorm[activeTeam]);
        g_monActiveTurnIsVip = isVip;

        const bool inTurnWindow = (mainState == kMainState_InitTurn || mainState == kMainState_InTurn ||
                                   mainState == 8 || mainState == 9);
        if (inTurnWindow) {
            if (isVip) {
                if (!g_monInVipTurn[activeTeam]) {
                    SnapshotTeamArsenal(teamMan, activeTeam);
                    g_monInVipTurn[activeTeam] = true;
                    const bool tpReady = ((g_monVipTurnCount[activeTeam] % 3) == 0);
                    ++g_monVipTurnCount[activeTeam];
                    EnforceMonarchLoadout(teamMan, activeTeam, true, tpReady);
                    if (g_log) {
                        g_log("[WildModes][Monarch] Team %d Monarch turn #%d (teleport=%d)",
                              activeTeam, g_monVipTurnCount[activeTeam], tpReady ? 1 : 0);
                    }
                    if (g_toast) {
                        ShowWildToast(tpReady
                            ? "Monarch Turn: Defense & Teleport Ready!"
                            : "Monarch Turn: Girder, Prod & Parachute");
                    }
                } else if ((g_monTickCounter % 15u) == 0u) {
                    EnforceMonarchLoadout(teamMan, activeTeam, false, false);
                }
            } else {
                if (g_monInVipTurn[activeTeam]) {
                    g_monInVipTurn[activeTeam] = false;
                    RestoreTeamArsenal(teamMan, activeTeam);
                }
            }
        }
    } else {
        g_monActiveTurnIsVip = false;
    }

    g_monPrevMainState = mainState;
}

void SurrenderLosingTeams(void* teamMan, int winnerTeam) {
    for (int t = 0; t < kMaxTeams; ++t) {
        if (t == winnerTeam) continue;
        uint8_t td[kMaxTeamDataBytes];
        ReadTeamData(teamMan, t, td);
        if (CountAliveWorms(td) > 0) {
            td[OFF_TD_SURRENDER] = 1;
            WriteTeamData(teamMan, t, td);
        }
    }
}

void __fastcall Hook_DropCrate(void* crateMan, void* edx) {
    if (lua_runtime::AreCratesBlocked()) {
        return;
    }
    if (IsGunGameActive()) {
        const GunGameConfig cfg = ReadGunGameConfig();
        if (cfg.disableCrates) {
            return; // Block all crate drops in Gun Game!
        }
    }
    if (IsRussianRouletteActive()) {
        const RussianRouletteConfig cfg = ReadRussianRouletteConfig();
        if (cfg.disableCrates) {
            return; // Block all crate drops in Russian Roulette!
        }
    }
    auto orig = reinterpret_cast<OrigDropCrateFn>(ADDR_DROP_CRATE_ORIG);
    orig(crateMan, edx);
}

uint8_t __fastcall Hook_GetCraftingEnabled(void* scheme, void* edx) {
    if (lua_runtime::IsCraftingBlocked()) {
        return 0;
    }
    if (IsGunGameActive()) {
        const GunGameConfig cfg = ReadGunGameConfig();
        if (cfg.disableCrafting) {
            return 0; // Disable crafting natively for players & AI in Gun Game!
        }
    }
    if (IsRussianRouletteActive()) {
        return 0; // Disable crafting natively for players & AI in Russian Roulette!
    }
    if (IsMonarchActive() && g_monActiveTurnIsVip) {
        return 0; // Disable crafting on Monarch's turn!
    }
    auto orig = reinterpret_cast<OrigGetCraftEnFn>(ADDR_CRAFT_EN_ORIG);
    return orig(scheme, edx);
}

uint8_t __cdecl Hook_IsMatchCraftingEnabled() {
    if (lua_runtime::IsCraftingBlocked()) {
        return 0;
    }
    if (IsGunGameActive()) {
        const GunGameConfig cfg = ReadGunGameConfig();
        if (cfg.disableCrafting) {
            return 0; // Completely hides CraftPanelTab, bottom crafting UI, and disables CraftingMan!
        }
    }
    if (IsRussianRouletteActive()) {
        // Keep crafted slot widgets initialized & visible from match start so crafted rolls never hit null UI pointers;
        // Hook_GetCraftingEnabled, Hook_StartCraftingWeapon, and 0 ingredients still block all crafting.
        return 1;
    }
    if (IsMonarchActive() && g_monActiveTurnIsVip) {
        return 0;
    }
    auto orig = reinterpret_cast<OrigMatchCraftFn>(ADDR_MATCH_CRAFT_ORIG);
    return orig();
}

int CountContendingTeams(void* teamMan) {
    if (!teamMan) return 0;
    int count = 0;
    for (int t = 0; t < kMaxTeams; ++t) {
        uint8_t td[kMaxTeamDataBytes];
        ReadTeamData(teamMan, t, td);
        if (td[OFF_TD_SURRENDER] == 0u && CountAliveWorms(td) > 0) {
            ++count;
        }
    }
    return count;
}

void TrackFinalKillReplayState(int mainState) {
    if (!IsAnyWildModeActive() || !ADDR_TEAMMAN_SINGLETON) {
        g_replayLastTeamMan = nullptr;
        g_replayMatchHadMultiTeams = false;
        g_replayFinalTriggered = false;
        return;
    }
    void* teamMan = *reinterpret_cast<void* const*>(ADDR_TEAMMAN_SINGLETON);
    if (!teamMan || mainState < 4) {
        g_replayMatchHadMultiTeams = false;
        g_replayFinalTriggered = false;
        return;
    }
    if (teamMan != g_replayLastTeamMan) {
        g_replayLastTeamMan = teamMan;
        g_replayMatchHadMultiTeams = false;
        g_replayFinalTriggered = false;
    }
    if (mainState != 17 && mainState != 18) {
        if (CountContendingTeams(teamMan) >= 2) {
            g_replayMatchHadMultiTeams = true;
            g_replayFinalTriggered = false;
        }
    }
}

uint8_t __fastcall Hook_ShouldTriggerAutoReplay(void* replayMan, void* edx, int param2) {
    (void)edx;
    const auto& a = projectwmd::addr::Get();
    auto orig = reinterpret_cast<OrigShouldReplayFn>(a.fn_replay_check_orig);

    if (IsAnyWildModeActive() && ADDR_TEAMMAN_SINGLETON) {
        void* teamMan = *reinterpret_cast<void* const*>(ADDR_TEAMMAN_SINGLETON);
        if (teamMan && g_replayMatchHadMultiTeams) {
            const bool isMatchEnd = g_victoryTriggered || (CountContendingTeams(teamMan) <= 1);
            if (isMatchEnd) {
                if (!ReadFinalKillReplayEnabled()) {
                    return 0; // Global setting disabled: skip final-kill replay
                }
                if (!g_replayFinalTriggered) {
                    g_replayFinalTriggered = true;
                    if (g_log) {
                        g_log("[WildModes] Triggering Final Kill Replay!");
                    }
                    return 1;
                }
            }
        }
    }
    return orig ? orig(replayMan, param2) : 0;
}

uint32_t GetWormHandle(void* worm) {
    if (!worm) return 0xFFFFFFFFu;
    auto* vtbl = *reinterpret_cast<void***>(worm);
    using GetHdlFn = uint32_t (__thiscall*)(void*);
    return reinterpret_cast<GetHdlFn>(vtbl[0xF4 / 4])(worm);
}

bool GetWormPosition(void* worm, float* outX, float* outY) {
    if (!worm || !outX || !outY) return false;
    auto* vtbl = *reinterpret_cast<void***>(worm);
    using GetPosFn = float* (__thiscall*)(void*, float*);
    float pos[2] = {};
    reinterpret_cast<GetPosFn>(vtbl[0xBC / 4])(worm, pos);
    if (!std::isfinite(pos[0]) || !std::isfinite(pos[1])) return false;
    *outX = pos[0];
    *outY = pos[1];
    return true;
}

void ResetHotPotatoState() {
    g_hpInMatch           = false;
    g_hpPrevMainState     = -1;
    g_hpCarrierWorm       = nullptr;
    g_hpCarrierHandle     = 0xFFFFFFFFu;
    g_hpCarrierTeam       = -1;
    g_hpTurnsLeft         = 0;
    g_hpPassCooldownTicks = 0;
    g_hpTurnCounted       = false;
    g_hpPendingDeathArmed = false;
}

int RollHotPotatoFuse(const HotPotatoConfig& cfg) {
    if (cfg.fuseTurns >= 2 && cfg.fuseTurns <= 4) return cfg.fuseTurns;
    static std::mt19937 s_rng(std::random_device{}());
    return 2 + static_cast<int>(s_rng() % 3u);
}

void* PickRandomAliveWorm(void* teamMan, void* wormMan, void* excludeWorm) {
    if (!teamMan || !wormMan) return nullptr;
    uint8_t tdCache[kMaxTeams][kMaxTeamDataBytes];
    for (int t = 0; t < kMaxTeams; ++t) {
        ReadTeamData(teamMan, t, tdCache[t]);
    }

    uint32_t totalWorms = 0;
    std::memcpy(&totalWorms, static_cast<const uint8_t*>(wormMan) + 0x2C, sizeof(uint32_t));
    if (totalWorms > 48u) totalWorms = 48u;

    std::vector<void*> candidates;
    candidates.reserve(totalWorms);
    for (uint32_t i = 0; i < totalWorms; ++i) {
        void* w = *reinterpret_cast<void* const*>(static_cast<const uint8_t*>(wormMan) + 0x3C + i * 4);
        if (!w || w == excludeWorm) continue;
        const int wt = GetWormTeamIndex(w);
        if (wt < 0 || wt >= kMaxTeams) continue;
        if (tdCache[wt][OFF_TD_SURRENDER] != 0u) continue;
        if (GetWormHealth(w) <= 0) continue;
        candidates.push_back(w);
    }
    if (candidates.empty()) return nullptr;
    static std::mt19937 s_rng(std::random_device{}());
    std::uniform_int_distribution<size_t> dist(0, candidates.size() - 1);
    return candidates[dist(s_rng)];
}

void AssignHotPotatoCarrier(void* worm, int turns, const char* reasonToast) {
    if (!worm) {
        g_hpCarrierWorm   = nullptr;
        g_hpCarrierHandle = 0xFFFFFFFFu;
        g_hpCarrierTeam   = -1;
        return;
    }
    g_hpCarrierWorm   = worm;
    g_hpCarrierHandle = GetWormHandle(worm);
    g_hpCarrierTeam   = GetWormTeamIndex(worm);
    if (turns > 0) g_hpTurnsLeft = turns;

    if (g_log) {
        g_log("[WildModes][HotPotato] Carrier -> worm=%p hdl=0x%08X team=%d turns=%d",
              worm, g_hpCarrierHandle, g_hpCarrierTeam, g_hpTurnsLeft);
    }
    if (g_toast && reasonToast) {
        char msg[128];
        std::snprintf(msg, sizeof(msg), "%s Team %d (%dT)", reasonToast, g_hpCarrierTeam + 1, g_hpTurnsLeft);
        ShowWildToast(msg);
    }
}

void TickHotPotato(int mainState) {
    const auto& a = projectwmd::addr::Get();
    if (!ADDR_TEAMMAN_SINGLETON || !ADDR_TURNSTATS_SINGLETON || !ADDR_XOR_KEY || !a.g_wormman) {
        ResetHotPotatoState();
        return;
    }

    void* teamMan   = *reinterpret_cast<void* const*>(ADDR_TEAMMAN_SINGLETON);
    void* turnStats = *reinterpret_cast<void* const*>(ADDR_TURNSTATS_SINGLETON);
    void* wormMan   = *reinterpret_cast<void* const*>(a.g_wormman);
    if (!teamMan || !turnStats || !wormMan) {
        ResetHotPotatoState();
        g_hpLastTeamMan = nullptr;
        return;
    }

    if (mainState == 17 || mainState == 18 || mainState < 4) {
        return;
    }

    ++g_hpTickCounter;
    if (g_hpPassCooldownTicks > 0u) --g_hpPassCooldownTicks;

    const HotPotatoConfig cfg = ReadHotPotatoConfig();

    int alive[kMaxTeams] = {};
    int teamsWithAlive = 0;
    for (int t = 0; t < kMaxTeams; ++t) {
        uint8_t td[kMaxTeamDataBytes];
        ReadTeamData(teamMan, t, td);
        if (td[OFF_TD_SURRENDER] == 0u) {
            alive[t] = CountAliveWorms(td);
            if (alive[t] > 0) ++teamsWithAlive;
        }
    }

    if (!g_hpInMatch) {
        if (teamMan != g_hpLastTeamMan && teamsWithAlive >= 2) {
            ResetHotPotatoState();
            g_hpInMatch = true;
            g_hpLastTeamMan = teamMan;
            g_hpPrevMainState = mainState;
            void* firstCarrier = PickRandomAliveWorm(teamMan, wormMan, nullptr);
            AssignHotPotatoCarrier(firstCarrier, RollHotPotatoFuse(cfg), "Hot Potato!");
        }
        return;
    }

    if (teamsWithAlive <= 1) {
        ResetHotPotatoState();
        return;
    }

    int32_t activeTeam = -1;
    std::memcpy(&activeTeam, static_cast<const uint8_t*>(turnStats) + 0x40, sizeof(int32_t));

    // Re-assign if carrier died mid-turn (e.g. drowned or killed by normal weapon)
    if (!g_hpCarrierWorm || GetWormHealth(g_hpCarrierWorm) <= 0 ||
        g_hpCarrierTeam < 0 || g_hpCarrierTeam >= kMaxTeams || alive[g_hpCarrierTeam] <= 0) {
        if (mainState == kMainState_InitTurn || mainState == kMainState_InTurn) {
            void* nextCarrier = PickRandomAliveWorm(teamMan, wormMan, g_hpCarrierWorm);
            if (nextCarrier) {
                AssignHotPotatoCarrier(nextCarrier, RollHotPotatoFuse(cfg), "New Hot Potato!");
            }
        }
    }

    // Reset per-turn countdown flag on turn start
    if (mainState == kMainState_InitTurn && g_hpPrevMainState != kMainState_InitTurn) {
        g_hpTurnCounted = false;
        g_hpPendingDeathArmed = false;
    } else if (mainState == kMainState_InTurn && g_hpPrevMainState != kMainState_InTurn && g_hpPrevMainState != kMainState_InitTurn) {
        g_hpTurnCounted = false;
        g_hpPendingDeathArmed = false;
    }

    // Burning fuse sparks + smoke wisp when only 1 turn remains!
    if (g_hpCarrierWorm && g_hpTurnsLeft == 1 && (g_hpTickCounter % 12u) == 0u &&
        (mainState == kMainState_InitTurn || mainState == kMainState_InTurn) &&
        GetWormHealth(g_hpCarrierWorm) > 0) {
        float fx = 0.0f, fy = 0.0f;
        if (GetWormPosition(g_hpCarrierWorm, &fx, &fy)) {
            visual_remaster::SpawnFuseSparks(fx, fy + 16.0f);
        }
    }

    // Pass-by-touch (proximity tag) during active turn
    if (cfg.passByTouch && mainState == kMainState_InTurn && g_hpPassCooldownTicks == 0u &&
        g_hpCarrierWorm && GetWormHealth(g_hpCarrierWorm) > 0) {
        float cx = 0.0f, cy = 0.0f;
        if (GetWormPosition(g_hpCarrierWorm, &cx, &cy)) {
            uint32_t totalWorms = 0;
            std::memcpy(&totalWorms, static_cast<const uint8_t*>(wormMan) + 0x2C, sizeof(uint32_t));
            if (totalWorms > 48u) totalWorms = 48u;
            for (uint32_t i = 0; i < totalWorms; ++i) {
                void* w = *reinterpret_cast<void* const*>(static_cast<const uint8_t*>(wormMan) + 0x3C + i * 4);
                if (!w || w == g_hpCarrierWorm) continue;
                const int wt = GetWormTeamIndex(w);
                if (wt < 0 || wt >= kMaxTeams || wt == g_hpCarrierTeam || alive[wt] <= 0) continue;
                if (GetWormHealth(w) <= 0) continue;

                float wx = 0.0f, wy = 0.0f;
                if (GetWormPosition(w, &wx, &wy)) {
                    const float dx = wx - cx;
                    const float dy = wy - cy;
                    if ((dx * dx + dy * dy) <= (42.0f * 42.0f)) {
                        g_hpPassCooldownTicks = 90u; // ~1.5s anti-ping-pong cooldown
                        AssignHotPotatoCarrier(w, 0, "Tagged!");
                        break;
                    }
                }
            }
        }
    }

    // End of turn countdown: if carrier's team ended their turn still holding the potato, fuse ticks down!
    if (!g_hpTurnCounted && (mainState == 14 || mainState == 16) &&
        g_hpCarrierWorm && activeTeam >= 0 && activeTeam == g_hpCarrierTeam) {
        g_hpTurnCounted = true;
        --g_hpTurnsLeft;
        if (g_hpTurnsLeft <= 0) {
            void* victim = g_hpCarrierWorm;
            g_hpCarrierWorm   = nullptr;
            g_hpCarrierHandle = 0xFFFFFFFFu;
            g_hpCarrierTeam   = -1;

            float vx = 0.0f, vy = 0.0f;
            if (GetWormPosition(victim, &vx, &vy)) {
                g_hpPendingDeathArmed = true;
                g_hpPendingDeathX     = vx;
                g_hpPendingDeathY     = vy;
                g_hpPendingBlastPower = cfg.blastPower;
            }
            // Eliminate the carrier cleanly using its exact current HP (no ugly 9999 popup!)
            const int curHp = std::max(1, GetWormHealth(victim));
            if (a.fn_worm_adddamage_orig) {
                using AddDmgFn = void (__fastcall*)(void* worm, void* edx, int dmg, uint32_t arg2);
                reinterpret_cast<AddDmgFn>(a.fn_worm_adddamage_orig)(victim, nullptr, curHp, 0u);
            } else {
                SetWormHealth(victim, 0);
            }
            if (g_log) {
                g_log("[WildModes][HotPotato] Fuse expired! Carrier worm=%p (hp=%d) at (%.1f, %.1f)",
                      victim, curHp, vx, vy);
            }
        } else {
            if (g_toast) {
                char msg[96];
                std::snprintf(msg, sizeof(msg), "Hot Potato: %d turn%s left!",
                              g_hpTurnsLeft, g_hpTurnsLeft == 1 ? "" : "s");
                ShowWildToast(msg);
            }
        }
    }

    g_hpPrevMainState = mainState;
}

} // namespace

void Init(const ModRegistry* mods, ModeRegistry* modes, LogFn logFn, ShowToastFn toastFn) {
    g_mods  = mods;
    g_modes = modes;
    g_log   = logFn;
    g_toast = toastFn;
    g_inMatch = false;
    g_victoryTriggered = false;

    if (g_modes) {
        g_modes->RegisterMode(
            "gun_game",
            "Escalation",
            "wild_modes",
            "Every team starts on the same infinite weapon and advances a tier on each enemy elimination. Score the final kill with Prod or Fire Punch to win!");
        g_modes->RegisterMode(
            "russian_roulette",
            "Mystery",
            "wild_modes",
            "Every worm's turn rolls 1 random weapon or utility (normal or crafted) with 1 ammo. All other weapons and crafting are locked; Skip Go is always available.");
        g_modes->RegisterMode(
            "monarch",
            "Monarch",
            "wild_modes",
            "Each team has a larger, 300 HP Monarch (-35% knockback) with Girder, Prod, Parachute, Teleport (3T CD) & Skip Go. Bodyguards deal +15% damage while alive; Monarch death = instant defeat!");
        g_modes->RegisterMode(
            "hot_potato",
            "Hot Potato",
            "wild_modes",
            "One random worm carries a ticking Hot Potato above its head! Pass it to an enemy by damaging or touching them before the fuse hits 0 and explodes!");
    }
}

void __fastcall Hook_TriggerExplosion(void* explMan, void* edx, void* explDesc) {
    (void)edx;
    ModifyHotPotatoExplosion(explDesc);
    const auto& a = projectwmd::addr::Get();
    auto orig = reinterpret_cast<void (__thiscall*)(void*, void*)>(a.fn_trigger_explosion);
    if (orig) orig(explMan, explDesc);
}

bool InstallHooks(PatchCallSiteFn patchCallSite, PatchVtableEntryFn patchVtableEntry) {
    if (!patchCallSite) return false;

    const bool okDrop = patchCallSite(
        ADDR_DROP_CRATE_CALLSITE,
        nullptr,
        reinterpret_cast<void*>(&Hook_DropCrate));
    const bool okCraftMatch = patchCallSite(
        ADDR_CRAFT_EN_CALL_MATCH,
        nullptr,
        reinterpret_cast<void*>(&Hook_GetCraftingEnabled));
    const bool okCraftUi = patchCallSite(
        ADDR_CRAFT_EN_CALL_UI,
        nullptr,
        reinterpret_cast<void*>(&Hook_GetCraftingEnabled));

    const auto& matchCraftSites = projectwmd::addr::Get().cs_match_craft_all;
    int okMatchCraft = 0;
    for (uintptr_t site : matchCraftSites) {
        if (patchCallSite(site, nullptr, reinterpret_cast<void*>(&Hook_IsMatchCraftingEnabled))) {
            ++okMatchCraft;
        }
    }

    const auto& a = projectwmd::addr::Get();
    const bool okWormGfx = (patchVtableEntry && a.vt_worm_gfx && a.fn_worm_gfx_orig)
        ? patchVtableEntry(a.vt_worm_gfx, a.fn_worm_gfx_orig, reinterpret_cast<void*>(&Hook_Worm_GraphicUpdate))
        : false;
    const bool okReplayCheck = (a.cs_replay_check && a.fn_replay_check_orig)
        ? patchCallSite(a.cs_replay_check, nullptr, reinterpret_cast<void*>(&Hook_ShouldTriggerAutoReplay))
        : false;
    int okTrigExpl = 0;
    for (uintptr_t site : a.cs_trigger_explosion_all) {
        if (patchCallSite(site, nullptr, reinterpret_cast<void*>(&Hook_TriggerExplosion))) {
            ++okTrigExpl;
        }
    }

    if (g_log) {
        g_log("[WildModes] Hooks installed: CrateDropGate=%d CraftGate=%d/%d MatchCraftTab=%d/%u WormGfx=%d ReplayGate=%d TrigExpl=%d/%u",
              okDrop, okCraftMatch, okCraftUi, okMatchCraft, static_cast<unsigned>(matchCraftSites.size()),
              okWormGfx, okReplayCheck, okTrigExpl, static_cast<unsigned>(a.cs_trigger_explosion_all.size()));
    }
    return okDrop && okCraftMatch && !matchCraftSites.empty() && okMatchCraft == static_cast<int>(matchCraftSites.size());
}

bool IsCraftingDisabledForMatch() {
    if (lua_runtime::IsCraftingBlocked()) return true;
    if (IsGunGameActive()) {
        return ReadGunGameConfig().disableCrafting;
    }
    if (IsRussianRouletteActive()) {
        return true;
    }
    if (IsMonarchActive() && g_monActiveTurnIsVip) {
        return true;
    }
    return false;
}

int ScaleMonarchDamage(int damage) {
    if (!g_monInMatch || damage <= 0 || g_monActiveTurnIsVip) return damage;
    if (g_monActiveTeam >= 0 && g_monActiveTeam < kMaxTeams &&
        g_monWorm[g_monActiveTeam] && !g_monLost[g_monActiveTeam]) {
        // Command Aura: +15% damage dealt by bodyguards while their Monarch is alive
        return std::max(1, (damage * 115 + 50) / 100);
    }
    return damage;
}

void ScaleMonarchImpulse(void* worm, float* ix, float* iy) {
    if (!g_monInMatch || !worm || !ix || !iy) return;
    // Royal Prod: when it's a Monarch's turn, impulses on other worms are boosted (2.2x)
    if (g_monActiveTurnIsVip && g_monActiveTeam >= 0 && g_monActiveTeam < kMaxTeams &&
        worm != g_monWorm[g_monActiveTeam]) {
        *ix *= 2.2f;
        *iy *= 2.2f;
    }
    for (int t = 0; t < kMaxTeams; ++t) {
        if (g_monWorm[t] == worm && !g_monLost[t]) {
            // Heavyweight: 35% less knockback on the Monarch
            *ix *= 0.65f;
            *iy *= 0.65f;
            break;
        }
    }
}

void OnWormDamaged(void* victimWorm, int damage, bool wormDied) {
    if (!IsHotPotatoActive() || !g_hpInMatch || damage <= 0 || !victimWorm) return;

    if (victimWorm == g_hpCarrierWorm && wormDied) {
        g_hpCarrierWorm   = nullptr;
        g_hpCarrierHandle = 0xFFFFFFFFu;
        g_hpCarrierTeam   = -1;
        return;
    }

    if (wormDied || !ADDR_TURNSTATS_SINGLETON) return;
    void* turnStats = *reinterpret_cast<void* const*>(ADDR_TURNSTATS_SINGLETON);
    if (!turnStats) return;

    int32_t activeTeam = -1;
    std::memcpy(&activeTeam, static_cast<const uint8_t*>(turnStats) + 0x40, sizeof(int32_t));
    if (activeTeam >= 0 && activeTeam == g_hpCarrierTeam) {
        const int victimTeam = GetWormTeamIndex(victimWorm);
        if (victimTeam >= 0 && victimTeam < kMaxTeams && victimTeam != g_hpCarrierTeam) {
            g_hpPassCooldownTicks = 90u;
            AssignHotPotatoCarrier(victimWorm, 0, "Hot Potato passed!");
        }
    }
}

uint32_t g_hpCachedStdParticle   = 0;
uint32_t g_hpCachedHeavyParticle = 0;

void ModifyHotPotatoExplosion(void* explDesc) {
    if (!explDesc) return;
    auto* base = static_cast<uint8_t*>(explDesc);

    // Cache particle hashes from real weapon explosions (Bazooka/Grenade/Dynamite/Banana/Holy)
    // so Hot Potato death explosions can reuse Dynamite's native particle effect without spawning anything!
    float curGouge = 0.0f;
    uint32_t curPart = 0;
    std::memcpy(&curGouge, base + 0x1C, sizeof(float));
    std::memcpy(&curPart,  base + 0x50, sizeof(uint32_t));
    if (curPart != 0u) {
        if (curGouge >= 220.0f) {
            g_hpCachedHeavyParticle = curPart;
        } else if (curGouge >= 150.0f && g_hpCachedStdParticle == 0u) {
            g_hpCachedStdParticle = curPart;
        }
    }

    if (!IsHotPotatoActive() || !g_hpPendingDeathArmed) return;

    float posX = 0.0f, posY = 0.0f;
    std::memcpy(&posX, base + 0x10, sizeof(float));
    std::memcpy(&posY, base + 0x14, sizeof(float));

    const float worldY = -posY;
    const float dx = posX - g_hpPendingDeathX;
    const float dy = worldY - g_hpPendingDeathY;
    if ((dx * dx + dy * dy) > (180.0f * 180.0f)) return;

    g_hpPendingDeathArmed = false;

    float gougeRad = 0.0f, shockMinR = 0.0f, shockRange = 0.0f, shockMinD = 0.0f, shockDmg = 0.0f;
    float pushMinR = 0.0f, pushRange = 0.0f, pushMinF = 0.0f, pushForce = 0.0f;
    std::memcpy(&gougeRad,   base + 0x1C, sizeof(float));
    std::memcpy(&shockMinR,  base + 0x28, sizeof(float));
    std::memcpy(&shockRange, base + 0x2C, sizeof(float));
    std::memcpy(&shockMinD,  base + 0x30, sizeof(float));
    std::memcpy(&shockDmg,   base + 0x34, sizeof(float));
    std::memcpy(&pushMinR,   base + 0x38, sizeof(float));
    std::memcpy(&pushRange,  base + 0x3C, sizeof(float));
    std::memcpy(&pushMinF,   base + 0x40, sizeof(float));
    std::memcpy(&pushForce,  base + 0x44, sizeof(float));

    float wantGouge = 310.0f, wantMinR = 120.0f, wantRange = 420.0f, wantMinD = 35.0f, wantDmg = 95.0f;
    float wantMinF = 14.0f, wantPush = 34.0f;
    const char* wantSound = "DynamiteExplosion";
    if (g_hpPendingBlastPower == 0) {
        wantGouge = 210.0f; wantMinR = 80.0f; wantRange = 280.0f; wantMinD = 20.0f; wantDmg = 65.0f;
        wantMinF = 10.0f; wantPush = 24.0f;
    } else if (g_hpPendingBlastPower >= 2) {
        wantGouge = 400.0f; wantMinR = 160.0f; wantRange = 540.0f; wantMinD = 55.0f; wantDmg = 140.0f;
        wantMinF = 20.0f; wantPush = 42.0f;
        wantSound = "HolyExplosion";
    }

    gougeRad   = std::max(gougeRad, wantGouge);
    shockMinR  = std::max(shockMinR, wantMinR);
    shockRange = std::max(shockRange, wantRange);
    shockMinD  = std::max(shockMinD, wantMinD);
    shockDmg   = std::max(shockDmg, wantDmg);
    pushMinR   = std::max(pushMinR, wantMinR);
    pushRange  = std::max(pushRange, wantRange);
    pushMinF   = std::max(pushMinF, wantMinF);
    pushForce  = std::max(pushForce, wantPush);

    std::memcpy(base + 0x1C, &gougeRad,   sizeof(float));
    std::memcpy(base + 0x28, &shockMinR,  sizeof(float));
    std::memcpy(base + 0x2C, &shockRange, sizeof(float));
    std::memcpy(base + 0x30, &shockMinD,  sizeof(float));
    std::memcpy(base + 0x34, &shockDmg,   sizeof(float));
    std::memcpy(base + 0x38, &pushMinR,   sizeof(float));
    std::memcpy(base + 0x3C, &pushRange,  sizeof(float));
    std::memcpy(base + 0x40, &pushMinF,   sizeof(float));
    std::memcpy(base + 0x44, &pushForce,  sizeof(float));
    base[0x54] = 0u; // LimitDamage = false

    // Apply Dynamite / heavy explosion particle effect, sound & shake/giblet parameters directly!
    const uint32_t chosenPart = (g_hpCachedHeavyParticle != 0u) ? g_hpCachedHeavyParticle : g_hpCachedStdParticle;
    if (chosenPart != 0u) {
        std::memcpy(base + 0x50, &chosenPart, sizeof(uint32_t));
    }
    std::memset(base + 0x5D, 0, 0x40);
    std::snprintf(reinterpret_cast<char*>(base + 0x5D), 0x3F, "%s", wantSound);

    const float shakeDur = 0.75f, shakeFade = 0.45f, shakeMag = 28.0f, shakeFreqX = 22.0f, shakeFreqY = 25.0f, giblet = 2.0f;
    std::memcpy(base + 0xA4, &shakeDur,   sizeof(float));
    std::memcpy(base + 0xA8, &shakeFade,  sizeof(float));
    std::memcpy(base + 0xAC, &shakeMag,   sizeof(float));
    std::memcpy(base + 0xB0, &shakeMag,   sizeof(float));
    std::memcpy(base + 0xB4, &shakeFreqX, sizeof(float));
    std::memcpy(base + 0xB8, &shakeFreqY, sizeof(float));
    std::memcpy(base + 0xBC, &giblet,     sizeof(float));

    if (g_log) {
        g_log("[WildModes][HotPotato] Supercharged death explosion at (%.1f, %.1f): gouge=%.0f range=%.0f dmg=%.0f..%.0f part=0x%08X snd=%s!",
              posX, posY, gougeRad, shockRange, shockMinD, shockDmg, chosenPart, wantSound);
    }
    if (g_toast) {
        ShowWildToast("BOOM! Hot Potato detonated!");
    }
}

bool GetHotPotatoOverheadAlert(uint32_t wormHandle, int* outDangerTier, int* outTurnsLeft) {
    if (!IsHotPotatoActive() || !g_hpInMatch || wormHandle == 0xFFFFFFFFu) return false;
    if (wormHandle != g_hpCarrierHandle || g_hpTurnsLeft <= 0) return false;
    if (outDangerTier) *outDangerTier = (g_hpTurnsLeft <= 1) ? 3 : 2;
    if (outTurnsLeft)  *outTurnsLeft  = g_hpTurnsLeft;
    return true;
}

void OnTurnLogicTick(int mainState) {
    lua_runtime::OnTurnLogicTick();
    TrackFinalKillReplayState(mainState);

    if (IsHotPotatoActive()) {
        g_inMatch = false;
        g_victoryTriggered = false;
        g_rrInMatch = false;
        ResetMonarchState();
        g_monLastTeamMan = nullptr;
        TickHotPotato(mainState);
        return;
    }
    ResetHotPotatoState();
    g_hpLastTeamMan = nullptr;

    if (IsMonarchActive()) {
        g_inMatch = false;
        g_victoryTriggered = false;
        g_rrInMatch = false;
        TickMonarch(mainState);
        return;
    }
    ResetMonarchState();
    g_monLastTeamMan = nullptr;

    if (IsRussianRouletteActive()) {
        g_inMatch = false;
        g_victoryTriggered = false;
        TickRussianRoulette(mainState);
        return;
    }
    g_rrInMatch = false;
    g_rrPrevMainState = -1;
    g_rrTurnCount = 0;
    ResetRussianRouletteRolls();
    g_rrRolledThisTurn = false;

    if (!IsGunGameActive()) {
        g_inMatch = false;
        g_victoryTriggered = false;
        return;
    }

    if (!ADDR_TEAMMAN_SINGLETON || !ADDR_TURNSTATS_SINGLETON || !ADDR_XOR_KEY) {
        static bool s_loggedMissingAddr = false;
        if (!s_loggedMissingAddr && g_log) {
            s_loggedMissingAddr = true;
            g_log("[WildModes][GunGame] ERROR: Missing resolved address (teamman=0x%08lX turnstats=0x%08lX xorkey=0x%08lX)",
                  (unsigned long)ADDR_TEAMMAN_SINGLETON,
                  (unsigned long)ADDR_TURNSTATS_SINGLETON,
                  (unsigned long)ADDR_XOR_KEY);
        }
        g_inMatch = false;
        return;
    }

    void* teamMan   = *reinterpret_cast<void* const*>(ADDR_TEAMMAN_SINGLETON);
    void* turnStats = *reinterpret_cast<void* const*>(ADDR_TURNSTATS_SINGLETON);
    if (!teamMan || !turnStats) {
        static bool s_loggedNullPtr = false;
        if (!s_loggedNullPtr && g_log) {
            s_loggedNullPtr = true;
            g_log("[WildModes][GunGame] Waiting for singletons: teamMan=%p turnStats=%p", teamMan, turnStats);
        }
        g_inMatch = false;
        return;
    }

    if (mainState == 17 || mainState == 18 || mainState < 4) {
        return;
    }

    ++g_tickCounter;
    const GunGameConfig cfg = ReadGunGameConfig();
    const int lastTier = std::max(0, cfg.ladderLen - 1);

    int alive[kMaxTeams] = {};
    int teamsWithAlive = 0;
    for (int t = 0; t < kMaxTeams; ++t) {
        uint8_t td[kMaxTeamDataBytes];
        ReadTeamData(teamMan, t, td);
        alive[t] = CountAliveWorms(td);
        if (alive[t] > 0) ++teamsWithAlive;
    }

    if (!g_inMatch) {
        if (teamsWithAlive >= 2) {
            g_inMatch = true;
            g_victoryTriggered = false;
            g_ggPrevMainState = mainState;
            g_ggLastToastTurnTeam = -1;
            g_ggTurnToastShown = false;
            for (int t = 0; t < kMaxTeams; ++t) {
                g_teamTier[t]  = 0;
                g_prevAlive[t] = alive[t];
                if (alive[t] > 0) {
                    EnforceTeamGunGameInventory(teamMan, t, cfg.ladder[0], cfg.mobilityKit);
                }
            }
            if (g_log) {
                g_log("[WildModes][GunGame] Match started! (%d teams, %d tiers, start=%s, final=%s)",
                      teamsWithAlive, cfg.ladderLen,
                      WeaponNameForLog(cfg.ladder[0]), WeaponNameForLog(cfg.ladder[lastTier]));
            }
            if (g_toast) {
                char msg[128];
                std::snprintf(msg, sizeof(msg), "Escalation: %s (1/%d)",
                              WeaponNameForLog(cfg.ladder[0]), cfg.ladderLen);
                ShowWildToast(msg);
            }
        }
        return;
    }

    if (teamsWithAlive <= 1) {
        g_inMatch = false;
        return;
    }

    int32_t activeTeam = -1;
    std::memcpy(&activeTeam, static_cast<const uint8_t*>(turnStats) + 0x40, sizeof(int32_t));

    // Turn-start progress toast
    const bool enteredInitTurn = (mainState == kMainState_InitTurn && g_ggPrevMainState != kMainState_InitTurn);
    const bool enteredInTurn   = (mainState == kMainState_InTurn && g_ggPrevMainState != kMainState_InTurn);
    if (mainState == 11 || mainState == 12 || mainState == 14) {
        g_ggTurnToastShown = false;
    }
    if ((enteredInitTurn || (enteredInTurn && !g_ggTurnToastShown)) &&
        activeTeam >= 0 && activeTeam < kMaxTeams && alive[activeTeam] > 0) {
        g_ggTurnToastShown = true;
        if (g_toast && g_tickCounter > 30u) {
            const int tier = std::clamp(g_teamTier[activeTeam], 0, lastTier);
            char msg[128];
            std::snprintf(msg, sizeof(msg), "Team %d: %s (%d/%d)",
                          activeTeam + 1, WeaponNameForLog(cfg.ladder[tier]), tier + 1, cfg.ladderLen);
            ShowWildToast(msg);
        }
    }
    g_ggPrevMainState = mainState;

    // Detect any enemy worm elimination (explosions, guns, melee, AND water drowns like Prod/Bat!)
    if (!g_victoryTriggered && activeTeam >= 0 && activeTeam < kMaxTeams) {
        int enemyKills = 0;
        for (int t = 0; t < kMaxTeams; ++t) {
            if (t == activeTeam) continue;
            if (alive[t] < g_prevAlive[t]) {
                enemyKills += (g_prevAlive[t] - alive[t]);
            }
        }

        if (enemyKills > 0) {
            bool leveledUp = false;
            for (int k = 0; k < enemyKills; ++k) {
                if (g_teamTier[activeTeam] >= lastTier) {
                    g_victoryTriggered = true;
                    if (g_log) {
                        g_log("[WildModes][GunGame] Team %d scored FINAL ELIMINATION with %s -> VICTORY!",
                              activeTeam, WeaponNameForLog(cfg.ladder[lastTier]));
                    }
                    if (g_toast) {
                        ShowWildToast("Escalation: Victory!");
                    }
                    SurrenderLosingTeams(teamMan, activeTeam);
                    break;
                } else {
                    ++g_teamTier[activeTeam];
                    leveledUp = true;
                    if (g_log) {
                        g_log("[WildModes][GunGame] Team %d leveled up -> Tier %d/%d (%s)",
                              activeTeam, g_teamTier[activeTeam] + 1, cfg.ladderLen,
                              WeaponNameForLog(cfg.ladder[g_teamTier[activeTeam]]));
                    }
                    if (g_toast) {
                        char msg[128];
                        std::snprintf(msg, sizeof(msg), "Escalation: %s (%d/%d)",
                                      WeaponNameForLog(cfg.ladder[g_teamTier[activeTeam]]),
                                      g_teamTier[activeTeam] + 1, cfg.ladderLen);
                        ShowWildToast(msg);
                    }
                }
            }
            if (leveledUp && !g_victoryTriggered && cfg.tierHeal) {
                void* curWorm = GetCurrentWormPtr();
                if (curWorm && GetWormTeamIndex(curWorm) == activeTeam) {
                    const int hp = GetWormHealth(curWorm);
                    if (hp > 0) {
                        SetWormHealth(curWorm, hp + 25);
                    }
                }
            }
            // Immediately apply the new infinite weapon to the whole team!
            EnforceTeamGunGameInventory(teamMan, activeTeam, cfg.ladder[g_teamTier[activeTeam]], cfg.mobilityKit);
        } else if (cfg.demotion && alive[activeTeam] < g_prevAlive[activeTeam] && g_teamTier[activeTeam] > 0) {
            // Self-elimination (suicide) demotes active team 1 tier
            --g_teamTier[activeTeam];
            if (g_log) {
                g_log("[WildModes][GunGame] Team %d self-eliminated -> Demoted to Tier %d/%d (%s)",
                      activeTeam, g_teamTier[activeTeam] + 1, cfg.ladderLen,
                      WeaponNameForLog(cfg.ladder[g_teamTier[activeTeam]]));
            }
            if (g_toast) {
                char msg[128];
                std::snprintf(msg, sizeof(msg), "Demoted! Team %d -> %s (%d/%d)",
                              activeTeam + 1, WeaponNameForLog(cfg.ladder[g_teamTier[activeTeam]]),
                              g_teamTier[activeTeam] + 1, cfg.ladderLen);
                ShowWildToast(msg);
            }
            EnforceTeamGunGameInventory(teamMan, activeTeam, cfg.ladder[g_teamTier[activeTeam]], cfg.mobilityKit);
        }
    }

    for (int t = 0; t < kMaxTeams; ++t) {
        g_prevAlive[t] = alive[t];
    }

    // Periodically enforce Gun Game inventory lock (~4 times/sec) so crafting/crates can never leak weapons
    if ((g_tickCounter % 15u) == 0u) {
        for (int t = 0; t < kMaxTeams; ++t) {
            if (alive[t] > 0) {
                const int tier = std::clamp(g_teamTier[t], 0, lastTier);
                EnforceTeamGunGameInventory(teamMan, t, cfg.ladder[tier], cfg.mobilityKit);
            }
        }
    }
}

} // namespace wild_modes
} // namespace projectwmd
