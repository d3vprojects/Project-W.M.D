#include "core/core_qol.h"

#include "core/addresses.h"
#include "core/mod_registry.h"
#include "modules/wild_modes/wild_modes.h"
#include "modules/hitstop/hitstop.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>

namespace projectwmd {
namespace core_qol {

namespace {

// Ghidra-verified RewardsMan singleton (FUN_0078CCA0 -> DAT_0e0793f0 = this)
// 12 std::vector<RewardEntry*> at +0x34 + cat * 0x0C (cat = 0..11)
// RewardEntry: +0x30 (uint8_t m_bUnlocked), +0x33 (uint8_t m_bSeenInFrontEnd)
#define ADDR_REWARDSMAN_SINGLETON (projectwmd::addr::Get().g_rewardsman)
constexpr size_t    OFF_REWARDS_VECTORS       = 0x34;
constexpr int       kRewardCategoryCount      = 12;
constexpr size_t    OFF_ENTRY_UNLOCKED        = 0x30;
constexpr size_t    OFF_ENTRY_SEEN            = 0x33;

// Ghidra-verified Extended Scheme physics offsets
constexpr size_t    OFF_PHYS_GRAVITY          = 0x9714; // float PhysicsMan::WorldGravity
constexpr size_t    OFF_PHYS_MAX_WIND         = 0x971C; // float PhysicsMan::WorldMaxWind
constexpr size_t    OFF_ENTITY_BOUNCE_X       = 0x30C;  // float PhysicsEntity wall restitution
constexpr size_t    OFF_ENTITY_BOUNCE_Y       = 0x310;  // float PhysicsEntity floor/ceiling restitution
constexpr size_t    OFF_ENTITY_FRICTION       = 0x314;  // float PhysicsEntity surface friction

using OrigWormReboundFn      = void (__fastcall*)(void* self, void* edx, void* other, int dir);
using OrigTaskManTickSimFn   = void (__stdcall*)(void* taskMan, float gameTime);
using OrigGetNumPlayersFn    = uint32_t (__fastcall*)(void* netSetup, void* edx);
using OrigRoundEnderUpdFn    = float (__stdcall*)(void* self, float dt);
using OrigWormSelectEnFn     = uint8_t (__cdecl*)(uint32_t teamIdx);
using OrigStartCraftingFn    = void (__fastcall*)(void* craftMan, void* edx, uint32_t teamIdx, int32_t equipId, uint8_t fromNet);
using CraftTaskCompleteFn    = void (__thiscall*)(void* craftTask);
using OrigWpGetUserTeamFn    = int (__cdecl*)(int userId);
using IsTeamAiFn             = uint8_t (__cdecl*)(int teamIdx);
using IsOnlineFn             = uint8_t (__thiscall*)(void* netMan);

const ModRegistry* g_registry = nullptr;
LogFn g_log = nullptr;
ToastFn g_toast = nullptr;
bool g_lastAppliedEnable = false;
bool g_hasAppliedOnce = false;
uint32_t g_lastRevision = 0;
std::unordered_map<void*, uint8_t> g_origUnlocked;

// PhysicsMan baseline capture (resets automatically whenever a new match creates a new PhysicsMan)
void*  g_lastPhysMan       = nullptr;
float  g_baseGravity       = 0.0f;
float  g_baseMaxWind       = 0.0f;
float  g_lastGravMult      = 1.0f;
float  g_lastWindMult      = 1.0f;
bool   g_physBaselineValid = false;

// Per-scheme Extended Scheme values (persisted in projectwmd_schemes.ini)
struct ExtendedSchemeValues {
    int bouncing  = 0; // 0=Off, 1=Low, 2=Classic, 3=Rubber
    int gravity   = 0; // 0=Normal, 1=Moon (0.4x), 2=Low (0.65x), 3=Heavy (1.5x)
    int wind      = 0; // 0=Normal, 1=No Wind (0x), 2=Strong (2x), 3=Extreme (3x)
    int damage    = 1; // 0=50%, 1=100%, 2=150%, 3=200%, 4=300%
    int walkSpeed = 1; // 0=Slow (0.5x), 1=Normal, 2=Fast (1.5x), 3=Turbo (2x), 4=Sonic (3x)
};

static const char* const kBounceOpts[] = { "Off", "Low", "Classic", "Rubber" };
static const char* const kGravOpts[]   = { "Normal", "Moon (0.4x)", "Low (0.65x)", "Heavy (1.5x)" };
static const char* const kWindOpts[]   = { "Normal", "No Wind (0x)", "Strong (2x)", "Extreme (3x)" };
static const char* const kDmgOpts[]    = { "50%", "100%", "150%", "200%", "300%" };
static const char* const kWalkOpts[]   = { "Slow (0.5x)", "Normal", "Fast (1.5x)", "Turbo (2x)", "Sonic (3x)" };

std::unordered_map<std::string, ExtendedSchemeValues> g_savedSchemes;
std::string          g_activeSchemeName;
ExtendedSchemeValues g_activeScheme{};
ULONGLONG            g_pendingSaveTickMs = 0;

// Solo Sandbox state (auto-enabled when starting Local Lobby with 1 Human Player)
bool     g_soloSandboxRequested = false;
bool     g_sandboxModeSelected  = false;
bool     g_lobbySlot0IsCpuFlag  = false;
void*    g_soloLastTeamMan      = nullptr;
bool     g_soloToastShown       = false;
uint32_t g_soloTickCounter      = 0;

constexpr size_t OFF_TM_TEAMDATA       = 0x6C;
constexpr size_t kDefaultTeamDataBytes = 0x698;
constexpr size_t kMaxTeamDataBytes     = 0x1000;
constexpr int    kMaxTeams             = 6;
constexpr int    kEquipCount           = 0x84;
constexpr size_t OFF_TD_WORM_CNT       = 0x04;
constexpr size_t OFF_TD_ALIVE_ARR      = 0xC8;
constexpr size_t OFF_TD_AMMO_ARR       = 0x15D;
constexpr size_t OFF_TD_DELAY_ARR      = 0x1E1;
constexpr size_t OFF_TM_DIRTY_BASE     = 0x291C;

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

size_t GetDirtyArrayOffset() {
    const size_t stride = GetTeamDataStride();
    const ptrdiff_t delta = static_cast<ptrdiff_t>(stride) - static_cast<ptrdiff_t>(kDefaultTeamDataBytes);
    return static_cast<size_t>(static_cast<ptrdiff_t>(OFF_TM_DIRTY_BASE) + 6 * delta);
}

void ReadTeamData(void* teamMan, int teamIdx, uint8_t outBuf[kMaxTeamDataBytes]) {
    const size_t stride = GetTeamDataStride();
    const size_t dwordsCnt = stride / 4;
    const uint32_t key = *reinterpret_cast<const uint32_t*>(projectwmd::addr::Get().g_xor_key);
    const auto* src = static_cast<const uint8_t*>(teamMan) + OFF_TM_TEAMDATA + static_cast<size_t>(teamIdx) * stride;
    std::memcpy(outBuf, src, stride);
    auto* dwords = reinterpret_cast<uint32_t*>(outBuf);
    for (size_t i = 0; i < dwordsCnt; ++i) dwords[i] ^= key;
}

void WriteTeamData(void* teamMan, int teamIdx, const uint8_t inBuf[kMaxTeamDataBytes]) {
    const size_t stride = GetTeamDataStride();
    const size_t dwordsCnt = stride / 4;
    const uint32_t key = *reinterpret_cast<const uint32_t*>(projectwmd::addr::Get().g_xor_key);
    uint8_t tmp[kMaxTeamDataBytes];
    std::memcpy(tmp, inBuf, stride);
    auto* dwords = reinterpret_cast<uint32_t*>(tmp);
    for (size_t i = 0; i < dwordsCnt; ++i) dwords[i] ^= key;
    auto* dst = static_cast<uint8_t*>(teamMan) + OFF_TM_TEAMDATA + static_cast<size_t>(teamIdx) * stride;
    std::memcpy(dst, tmp, stride);
}

bool IsSoloSandboxActiveInMatch(int* outTeam0Alive = nullptr, int* outActiveTeams = nullptr) {
    if (outTeam0Alive) *outTeam0Alive = 0;
    if (outActiveTeams) *outActiveTeams = 0;
    if (!g_soloSandboxRequested && !g_sandboxModeSelected) return false;
    const auto& a = projectwmd::addr::Get();
    if (!a.resolved || !a.g_teamman || !a.g_xor_key) return false;
    void* teamMan = *reinterpret_cast<void* const*>(a.g_teamman);
    if (!teamMan) return false;

    int activeTeams = 0;
    int team0Alive = 0;
    uint8_t td[kMaxTeamDataBytes];
    for (int t = 0; t < kMaxTeams; ++t) {
        ReadTeamData(teamMan, t, td);
        uint32_t wCnt = 0;
        std::memcpy(&wCnt, td + OFF_TD_WORM_CNT, sizeof(uint32_t));
        if (wCnt > 0 && wCnt <= 8) {
            ++activeTeams;
            if (t == 0) {
                for (uint32_t w = 0; w < wCnt; ++w) {
                    if (td[OFF_TD_ALIVE_ARR + w] != 0) ++team0Alive;
                }
            }
        }
    }
    if (outTeam0Alive) *outTeam0Alive = team0Alive;
    if (outActiveTeams) *outActiveTeams = activeTeams;
    if (activeTeams == 0) return false;
    if (g_sandboxModeSelected) return true;
    return activeTeams == 1 && g_soloSandboxRequested;
}

void GrantSandboxInfiniteArsenal(void* teamMan) {
    const size_t stride = GetTeamDataStride();
    const size_t ingOff = (stride > kDefaultTeamDataBytes) ? 0x26Cu : 0x268u;
    constexpr int kBaseEquipCount = 49;
    constexpr size_t kEquipCount  = 132;
    uint8_t td[kMaxTeamDataBytes];

    for (int t = 0; t < kMaxTeams; ++t) {
        ReadTeamData(teamMan, t, td);
        uint32_t wCnt = 0;
        std::memcpy(&wCnt, td + OFF_TD_WORM_CNT, sizeof(uint32_t));
        if (wCnt == 0 || wCnt > 8) continue;

        bool changed = false;
        uint8_t* dirtyBase = static_cast<uint8_t*>(teamMan) + GetDirtyArrayOffset() + static_cast<size_t>(t) * kEquipCount;

        // Grant infinite ammo (0xFF) & 0 turn delay to BASE weapons (0..48) only!
        // Crafted weapons (>= 49) stay single-use (1x) so firing them frees the slot for more crafting.
        for (int id = 0; id < kBaseEquipCount; ++id) {
            if (id == 42 || id == 43 || id == 44 || id == 45) continue;
            if (td[OFF_TD_AMMO_ARR + id] != 0xFFu) {
                td[OFF_TD_AMMO_ARR + id] = 0xFFu;
                dirtyBase[id] = 1u;
                changed = true;
            }
            if (td[OFF_TD_DELAY_ARR + id] != 0u) {
                td[OFF_TD_DELAY_ARR + id] = 0u;
                dirtyBase[id] = 1u;
                changed = true;
            }
        }

        // Grant infinite crafting ingredients (99 each)
        uint8_t* ingDirty = (t == 0) ? (static_cast<uint8_t*>(teamMan) + GetDirtyArrayOffset() - 0x18) : nullptr;
        for (int i = 0; i < 4; ++i) {
            uint32_t curIng = 0;
            std::memcpy(&curIng, td + ingOff + static_cast<size_t>(i) * 4, sizeof(uint32_t));
            if (curIng < 99u) {
                const uint32_t maxIng = 99u;
                std::memcpy(td + ingOff + static_cast<size_t>(i) * 4, &maxIng, sizeof(uint32_t));
                if (ingDirty) ingDirty[i] = 1u;
                changed = true;
            }
        }

        if (changed) {
            WriteTeamData(teamMan, t, td);
        }
    }
}

std::string NormalizeSchemeName(const char* raw) {
    if (!raw) return {};
    std::string s(raw);
    // Trim leading/trailing ASCII whitespace and leading default-scheme star markers (UTF-8 ★ or *)
    auto isTrim = [](unsigned char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '*'; };
    while (!s.empty()) {
        if (s.size() >= 3 &&
            static_cast<unsigned char>(s[0]) == 0xE2 &&
            static_cast<unsigned char>(s[1]) == 0x98 &&
            static_cast<unsigned char>(s[2]) == 0x85) {
            s.erase(0, 3);
            continue;
        }
        if (isTrim(static_cast<unsigned char>(s.front()))) {
            s.erase(0, 1);
            continue;
        }
        break;
    }
    while (!s.empty() && isTrim(static_cast<unsigned char>(s.back()))) {
        s.pop_back();
    }
    return s;
}

void LoadSavedSchemesIni() {
    g_savedSchemes.clear();
    FILE* f = std::fopen("projectwmd_schemes.ini", "r");
    if (!f) return;

    std::string curSection;
    char line[512] = {};
    while (std::fgets(line, sizeof(line), f)) {
        size_t len = std::strlen(line);
        while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == '\n')) line[--len] = '\0';
        if (len == 0 || line[0] == ';' || line[0] == '#') continue;

        if (line[0] == '[' && line[len - 1] == ']' && len > 2) {
            curSection.assign(line + 1, len - 2);
            continue;
        }
        if (curSection.empty()) continue;

        char* eq = std::strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        const char* k = line;
        const int val = std::atoi(eq + 1);
        auto& st = g_savedSchemes[curSection];
        if (std::strcmp(k, "bouncing_worms") == 0)      st.bouncing  = std::clamp(val, 0, 3);
        else if (std::strcmp(k, "custom_gravity") == 0) st.gravity   = std::clamp(val, 0, 3);
        else if (std::strcmp(k, "wind_scale") == 0)     st.wind      = std::clamp(val, 0, 3);
        else if (std::strcmp(k, "damage_scale") == 0)   st.damage    = std::clamp(val, 0, 4);
        else if (std::strcmp(k, "walk_speed") == 0)     st.walkSpeed = std::clamp(val, 0, 4);
    }
    std::fclose(f);
}

void SaveAllSchemesIni() {
    FILE* f = std::fopen("projectwmd_schemes.ini", "w");
    if (!f) return;
    std::fprintf(f, "# ProjectWMD Extended Scheme Settings (per-scheme)\n");
    for (const auto& kv : g_savedSchemes) {
        if (kv.first.empty()) continue;
        const auto& v = kv.second;
        std::fprintf(f, "\n[%s]\n", kv.first.c_str());
        std::fprintf(f, "bouncing_worms=%d\n", v.bouncing);
        std::fprintf(f, "custom_gravity=%d\n", v.gravity);
        std::fprintf(f, "wind_scale=%d\n",     v.wind);
        std::fprintf(f, "damage_scale=%d\n",   v.damage);
        std::fprintf(f, "walk_speed=%d\n",     v.walkSpeed);
    }
    std::fclose(f);
}

bool IsBoolEnabled(const std::string& val) {
    return val != "false" && val != "FALSE" && val != "OFF" && val != "Off" && val != "off" && val != "0";
}

const ModEntry* FindCoreMod() {
    if (!g_registry) return nullptr;
    const int count = g_registry->Count();
    for (int i = 0; i < count; ++i) {
        const ModEntry* e = g_registry->Get(i);
        if (e && e->id == "projectwmd_core") return e;
    }
    return nullptr;
}

float GetBouncingTarget(float& outFrictionScale) {
    outFrictionScale = 1.0f;
    switch (g_activeScheme.bouncing) {
        case 1: outFrictionScale = 0.85f; return 0.58f; // Low
        case 2: outFrictionScale = 0.65f; return 0.78f; // Classic
        case 3: outFrictionScale = 0.35f; return 0.94f; // Rubber
        default: return 0.0f;
    }
}

float GetGravityMult() {
    switch (g_activeScheme.gravity) {
        case 1: return 0.40f; // Moon
        case 2: return 0.65f; // Low
        case 3: return 1.50f; // Heavy
        default: return 1.0f;
    }
}

float GetWindMult() {
    switch (g_activeScheme.wind) {
        case 1: return 0.0f; // No Wind
        case 2: return 2.0f; // Strong
        case 3: return 3.0f; // Extreme
        default: return 1.0f;
    }
}

float GetDamageMult() {
    switch (g_activeScheme.damage) {
        case 0: return 0.50f;
        case 2: return 1.50f;
        case 3: return 2.00f;
        case 4: return 3.00f;
        default: return 1.00f;
    }
}

bool IsMatchActive() {
    const auto& a = projectwmd::addr::Get();
    if (!a.resolved || !a.g_physicsman) return false;
    return *reinterpret_cast<void* const*>(a.g_physicsman) != nullptr;
}

bool IsGameWindowFocused() {
    HWND fg = GetForegroundWindow();
    if (!fg) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    return pid == GetCurrentProcessId();
}

void __fastcall Hook_Worm_Rebound(void* self, void* edx, void* other, int dir) {
    const auto& a = projectwmd::addr::Get();
    auto orig = reinterpret_cast<OrigWormReboundFn>(a.fn_worm_rebound_orig);
    if (!orig) return;

    float fricScale = 1.0f;
    const float targetBounce = IsOnlineSafeMode() ? 0.0f : GetBouncingTarget(fricScale);
    if (!self || targetBounce <= 0.01f) {
        orig(self, edx, other, dir);
        return;
    }

    auto* bytes = static_cast<uint8_t*>(self);
    float origBx = 0.0f;
    float origBy = 0.0f;
    float origFr = 0.0f;
    std::memcpy(&origBx, bytes + OFF_ENTITY_BOUNCE_X, sizeof(float));
    std::memcpy(&origBy, bytes + OFF_ENTITY_BOUNCE_Y, sizeof(float));
    std::memcpy(&origFr, bytes + OFF_ENTITY_FRICTION, sizeof(float));

    const float newBx = std::max(origBx, targetBounce);
    const float newBy = std::max(origBy, targetBounce);
    const float newFr = origFr * fricScale;
    std::memcpy(bytes + OFF_ENTITY_BOUNCE_X, &newBx, sizeof(float));
    std::memcpy(bytes + OFF_ENTITY_BOUNCE_Y, &newBy, sizeof(float));
    std::memcpy(bytes + OFF_ENTITY_FRICTION, &newFr, sizeof(float));

    orig(self, edx, other, dir);

    std::memcpy(bytes + OFF_ENTITY_BOUNCE_X, &origBx, sizeof(float));
    std::memcpy(bytes + OFF_ENTITY_BOUNCE_Y, &origBy, sizeof(float));
    std::memcpy(bytes + OFF_ENTITY_FRICTION, &origFr, sizeof(float));
}

void __stdcall Hook_TaskMan_TickSimulation(void* taskMan, float gameTime) {
    const auto& a = projectwmd::addr::Get();
    auto orig = reinterpret_cast<OrigTaskManTickSimFn>(a.fn_taskman_ticksim_orig);
    if (!orig) return;

    static uint32_t s_simTicks = 0;
    if ((++s_simTicks & 15u) == 0u) {
        SyncExtendedSchemePhysics();
    }

    // Always run 1 normal complete simulation tick first
    orig(taskMan, gameTime);

    // If Fast-Forward hotkey is held (and Hitstop isn't freezing/slowing time),
    // run (ff - 1) additional COMPLETE simulation ticks (including deferred destroy & message flush).
    const int ff = GetFastForwardMultiplier();
    if (ff <= 1) return;

    for (int i = 1; i < ff; ++i) {
        if (!IsMatchActive() || projectwmd::hitstop::GetCurrentIntensity() > 0.01f) {
            break;
        }
        orig(taskMan, gameTime);
    }
}

uint32_t __fastcall Hook_LobbyStart_GetNumPlayers(void* netSetup, void* edx) {
    const auto& a = projectwmd::addr::Get();
    auto orig = reinterpret_cast<OrigGetNumPlayersFn>(a.fn_netsetup_getnum_orig);
    if (!orig) return 0;
    const uint32_t n = orig(netSetup, edx);
    // Block starting when there is only 1 solo AI (allow 1 solo Human -> Solo Sandbox, or 2+ teams including 2+ AIs)
    if (n == 1 && netSetup) {
        if (g_lobbySlot0IsCpuFlag) {
            g_soloSandboxRequested = false;
            return 0;
        }
        g_soloSandboxRequested = true;
        g_soloLastTeamMan = nullptr;
        g_soloToastShown  = false;
        return 1;
    }
    g_soloSandboxRequested = false;
    return n;
}

float __stdcall Hook_BaseRoundEnder_LogicUpdate(void* self, float dt) {
    int aliveWorms = 0;
    int activeTeams = 0;
    if (IsSoloSandboxActiveInMatch(&aliveWorms, &activeTeams) && activeTeams == 1 && aliveWorms > 0) {
        // Prevent 1-team SoleSurvivor instant victory while player still has living worms
        const auto& a = projectwmd::addr::Get();
        if (a.g_logic_dt) {
            return *reinterpret_cast<const float*>(a.g_logic_dt);
        }
        return dt;
    }
    const auto& a = projectwmd::addr::Get();
    auto orig = reinterpret_cast<OrigRoundEnderUpdFn>(a.fn_roundender_upd_orig);
    return orig ? orig(self, dt) : dt;
}

uint8_t __cdecl Hook_WormSelectEnabled(uint32_t teamIdx) {
    if (IsSoloSandboxActiveInMatch()) {
        return 1u;
    }
    const auto& a = projectwmd::addr::Get();
    auto orig = reinterpret_cast<OrigWormSelectEnFn>(a.fn_wormselect_en_orig);
    return orig ? orig(teamIdx) : 0u;
}

void __fastcall Hook_StartCraftingWeapon(void* craftMan, void* edx, uint32_t teamIdx, int32_t equipId, uint8_t fromNet) {
    if (projectwmd::wild_modes::IsCraftingDisabledForMatch()) {
        return;
    }
    const auto& a = projectwmd::addr::Get();
    auto orig = reinterpret_cast<OrigStartCraftingFn>(a.fn_start_crafting_orig);
    if (orig) {
        orig(craftMan, edx, teamIdx, equipId, fromNet);
    }
    // In Solo Sandbox, complete crafting immediately on click & refill ingredients!
    if (craftMan && !fromNet && teamIdx < static_cast<uint32_t>(kMaxTeams) &&
        IsSoloSandboxActiveInMatch() && a.fn_crafttask_complete) {
        void* taskPtr = static_cast<uint8_t*>(craftMan) + 0x30 + static_cast<size_t>(teamIdx) * 0xA0;
        auto completeFn = reinterpret_cast<CraftTaskCompleteFn>(a.fn_crafttask_complete);
        completeFn(taskPtr);
        if (a.g_teamman) {
            void* teamMan = *reinterpret_cast<void* const*>(a.g_teamman);
            if (teamMan) GrantSandboxInfiniteArsenal(teamMan);
        }
        if (g_log) {
            g_log("[SoloSandbox] Instant-crafted equipId=%d for team=%u", equipId, teamIdx);
        }
    }
}

bool IsCurrentMatchOnline() {
    const auto& a = projectwmd::addr::Get();
    if (!a.g_netman || !a.fn_is_online) return false;
    void* netMan = *reinterpret_cast<void* const*>(a.g_netman);
    if (!netMan) return false;
    return reinterpret_cast<IsOnlineFn>(a.fn_is_online)(netMan) != 0;
}

bool IsTeamAi(int teamIdx) {
    const auto& a = projectwmd::addr::Get();
    if (!a.fn_is_team_ai || teamIdx < 0 || teamIdx >= kMaxTeams) return false;
    return reinterpret_cast<IsTeamAiFn>(a.fn_is_team_ai)(teamIdx) != 0;
}

std::atomic<bool>     g_rmbUpPending{false};
std::atomic<uint32_t> g_rmbUpTimeMs{0};
std::atomic<uint32_t> g_wpLastNativeOpenMs{0};

int __cdecl Hook_WP_GetUserTeam(int userId) {
    const auto& a = projectwmd::addr::Get();
    auto orig = reinterpret_cast<OrigWpGetUserTeamFn>(a.fn_wp_get_user_team_orig);
    int origTeam = orig ? orig(userId) : -1;
    g_wpLastNativeOpenMs.store(GetTickCount(), std::memory_order_relaxed);
    // In offline local hotseat matches, all human players share keyboard/mouse input.
    // Always map weapon panel input to the active turn's team when it is a human's turn,
    // so Player 2+ can always open their own weapon panel regardless of slot/user ordering.
    int32_t activeTeam = -1;
    bool isAi = false;
    bool isOnline = IsCurrentMatchOnline();
    if (!isOnline && a.g_turnstats) {
        void* turnStats = *reinterpret_cast<void* const*>(a.g_turnstats);
        if (turnStats) {
            std::memcpy(&activeTeam, static_cast<const uint8_t*>(turnStats) + 0x40, sizeof(int32_t));
            isAi = (activeTeam >= 0 && activeTeam < kMaxTeams) ? IsTeamAi(activeTeam) : false;
        }
    }
    if (!isOnline && activeTeam >= 0 && activeTeam < kMaxTeams && !isAi) {
        if (a.g_wp_opened_team) {
            auto* opened = reinterpret_cast<int32_t*>(a.g_wp_opened_team);
            if (*opened != -1 && *opened != activeTeam) {
                *opened = -1;
            }
        }
        return activeTeam;
    }
    return origTeam;
}

} // namespace

void Init(const ModRegistry* registry, LogFn logFn, ToastFn toastFn) {
    g_registry = registry;
    g_log = logFn;
    g_toast = toastFn;
    g_hasAppliedOnce = false;
    g_lastRevision = 0;
    g_origUnlocked.clear();
    g_lastPhysMan = nullptr;
    g_physBaselineValid = false;
    g_activeSchemeName.clear();
    g_activeScheme = ExtendedSchemeValues{};
    g_pendingSaveTickMs = 0;
    g_soloSandboxRequested = false;
    g_soloLastTeamMan = nullptr;
    g_soloToastShown = false;
    LoadSavedSchemesIni();
}

float GetWalkSpeedMult() {
    switch (g_activeScheme.walkSpeed) {
        case 0: return 0.50f; // Slow
        case 2: return 1.50f; // Fast
        case 3: return 2.00f; // Turbo
        case 4: return 3.00f; // Sonic
        default: return 1.00f;
    }
}

using OrigWormWalkControlsFn = void(__thiscall*)(void* worm, float dt);

void __fastcall Hook_Worm_UpdateWalkControls(void* worm, void*, float dt) {
    const auto& a = projectwmd::addr::Get();
    auto orig = reinterpret_cast<OrigWormWalkControlsFn>(a.fn_worm_walk_controls_orig);
    if (!worm) {
        orig(worm, dt);
        return;
    }
    const float mult = GetWalkSpeedMult();
    if (std::fabs(mult - 1.0f) < 0.001f) {
        orig(worm, dt);
        return;
    }
    auto* ratePtr = reinterpret_cast<float*>(static_cast<uint8_t*>(worm) + 0x8D0);
    const float origRate = *ratePtr;
    *ratePtr = origRate * mult;
    orig(worm, dt);
    *ratePtr = origRate;
}

int GetExtendedSchemeOptionCount(int fieldIdx) {
    switch (fieldIdx) {
        case 0: return 4;
        case 1: return 4;
        case 2: return 4;
        case 3: return 5;
        case 4: return 5;
        default: return 0;
    }
}

const char* GetExtendedSchemeOptionLabel(int fieldIdx, int optIdx) {
    switch (fieldIdx) {
        case 0: return (optIdx >= 0 && optIdx < 4) ? kBounceOpts[optIdx] : "Off";
        case 1: return (optIdx >= 0 && optIdx < 4) ? kGravOpts[optIdx]   : "Normal";
        case 2: return (optIdx >= 0 && optIdx < 4) ? kWindOpts[optIdx]   : "Normal";
        case 3: return (optIdx >= 0 && optIdx < 5) ? kDmgOpts[optIdx]    : "100%";
        case 4: return (optIdx >= 0 && optIdx < 5) ? kWalkOpts[optIdx]   : "Normal";
        default: return "";
    }
}

int GetExtendedSchemeField(int fieldIdx) {
    switch (fieldIdx) {
        case 0: return g_activeScheme.bouncing;
        case 1: return g_activeScheme.gravity;
        case 2: return g_activeScheme.wind;
        case 3: return g_activeScheme.damage;
        case 4: return g_activeScheme.walkSpeed;
        default: return 0;
    }
}

void SetExtendedSchemeField(int fieldIdx, int optIdx) {
    SyncActiveSchemeFromEngine();
    const int n = GetExtendedSchemeOptionCount(fieldIdx);
    if (n <= 0) return;
    const int clamped = std::clamp(optIdx, 0, n - 1);
    switch (fieldIdx) {
        case 0: g_activeScheme.bouncing  = clamped; break;
        case 1: g_activeScheme.gravity   = clamped; break;
        case 2: g_activeScheme.wind      = clamped; break;
        case 3: g_activeScheme.damage    = clamped; break;
        case 4: g_activeScheme.walkSpeed = clamped; break;
        default: return;
    }
    // Mark vanilla SchemeMan::g_TemporaryScheme dirty flag (+0x14) so SAVE recognizes edits
    const auto& a = projectwmd::addr::Get();
    if (a.resolved && a.g_temporary_scheme) {
        auto* sb = reinterpret_cast<uint8_t*>(a.g_temporary_scheme);
        if (*reinterpret_cast<const uint32_t*>(sb + 0x04) != 0) {
            sb[0x14] = 1u;
        }
    }
    if (g_log) {
        static const char* const kFieldNames[5] = {
            "Bouncing Worms", "Custom Gravity", "Wind Multiplier", "Damage Scale", "Worm Walk Speed"
        };
        g_log("[ExtendedScheme] '%s' -> %s = %s",
              g_activeSchemeName.empty() ? "<unsaved>" : g_activeSchemeName.c_str(),
              kFieldNames[fieldIdx], GetExtendedSchemeOptionLabel(fieldIdx, clamped));
    }
}

void SyncActiveSchemeFromEngine() {
    const auto& a = projectwmd::addr::Get();
    if (!a.resolved || !a.g_temporary_scheme) return;

    const auto* sb = reinterpret_cast<const uint8_t*>(a.g_temporary_scheme);
    uint32_t handle = 0;
    std::memcpy(&handle, sb + 0x04, sizeof(uint32_t));
    if (handle == 0) return;

    const char* customName = nullptr;
    const char* internalName = nullptr;
    std::memcpy(&internalName, sb + 0x18, sizeof(const char*));
    std::memcpy(&customName,   sb + 0x1C, sizeof(const char*));

    const char* chosen = nullptr;
    if (customName) {
        int len = 0;
        std::memcpy(&len, customName - 8, sizeof(int));
        if (len > 0 && len < 256 && customName[0] != '\0') {
            chosen = customName;
        }
    }
    if (!chosen && internalName && internalName[0] != '\0') {
        chosen = internalName;
    }
    if (chosen) {
        OnSchemeSelected(chosen);
    }
}

bool IsBuiltInSchemeName(const std::string& name) {
    return name.rfind("FE.Scheme.", 0) == 0;
}

void OnSchemeSelected(const char* rawSchemeName) {
    const std::string norm = NormalizeSchemeName(rawSchemeName);
    if (norm.empty() || norm == g_activeSchemeName) return;

    const ULONGLONG now = GetTickCount64();
    const bool wasPendingNewSave = (g_pendingSaveTickMs != 0 && (now - g_pendingSaveTickMs) < 15000);
    g_activeSchemeName = norm;

    // Only treat as "Save As New Scheme" if we clicked SAVE on a read-only built-in scheme
    // AND the newly selected scheme is a brand-new custom scheme name (never a built-in FE.Scheme.*).
    if (wasPendingNewSave && !IsBuiltInSchemeName(g_activeSchemeName) &&
        g_savedSchemes.find(g_activeSchemeName) == g_savedSchemes.end()) {
        g_pendingSaveTickMs = 0;
        g_savedSchemes[g_activeSchemeName] = g_activeScheme;
        SaveAllSchemesIni();
        if (g_log) {
            g_log("[ExtendedScheme] Saved new scheme '%s' (bounce=%d grav=%d wind=%d dmg=%d)",
                  g_activeSchemeName.c_str(), g_activeScheme.bouncing, g_activeScheme.gravity,
                  g_activeScheme.wind, g_activeScheme.damage);
        }
        return;
    }

    // Any normal scheme switch immediately cancels any pending Save-As
    g_pendingSaveTickMs = 0;

    if (IsBuiltInSchemeName(g_activeSchemeName)) {
        g_activeScheme = ExtendedSchemeValues{};
    } else {
        auto it = g_savedSchemes.find(g_activeSchemeName);
        if (it != g_savedSchemes.end()) {
            g_activeScheme = it->second;
        } else {
            g_activeScheme = ExtendedSchemeValues{};
        }
    }

    if (g_log) {
        g_log("[ExtendedScheme] Loaded scheme '%s' (bounce=%d grav=%d wind=%d dmg=%d)",
              g_activeSchemeName.c_str(), g_activeScheme.bouncing, g_activeScheme.gravity,
              g_activeScheme.wind, g_activeScheme.damage);
    }
}

void OnSaveSchemeClicked() {
    SyncActiveSchemeFromEngine();
    if (g_activeSchemeName.empty()) return;

    if (IsBuiltInSchemeName(g_activeSchemeName)) {
        // Built-in schemes cannot be overwritten; arm Save-As so if the user confirms a new custom name,
        // the current Extended Scheme values are saved under that new custom scheme.
        g_pendingSaveTickMs = GetTickCount64();
        return;
    }

    // Existing custom scheme: save immediately and DO NOT arm Save-As!
    g_pendingSaveTickMs = 0;
    g_savedSchemes[g_activeSchemeName] = g_activeScheme;
    SaveAllSchemesIni();
    if (g_log) {
        g_log("[ExtendedScheme] Saved scheme '%s' (bounce=%d grav=%d wind=%d dmg=%d)",
              g_activeSchemeName.c_str(), g_activeScheme.bouncing, g_activeScheme.gravity,
              g_activeScheme.wind, g_activeScheme.damage);
    }
}

// cIP2_WP_Frame::Render (vtable +0x100) draws the 4 ingredient count numbers ("99")
// in immediate mode via XSimpleFont whenever (GetLocalTeam() != -1 && *g_teamman != nullptr).
// In Solo Sandbox (infinite ingredients), temporarily nulling *g_teamman around orig()
// skips ONLY the immediate-mode count draw block while preserving slide-in/out animations.
using WpFrameRenderFn = void(__thiscall*)(void* self);
using WidgetGetXFn    = float(__thiscall*)(void* self);

void __fastcall Hook_WP_Frame_Render(void* wpFrame, void*) {
    const auto& a = projectwmd::addr::Get();
    auto orig = reinterpret_cast<WpFrameRenderFn>(a.fn_wp_frame_render_orig);
    if (wpFrame) {
        auto** fields = reinterpret_cast<void**>(wpFrame);
        void* tabCraft = fields[0xC1];
        if (tabCraft) {
            static bool s_hidCraftTab = false;
            const bool hide = projectwmd::wild_modes::IsCraftingDisabledForMatch();
            if (hide || s_hidCraftTab) {
                auto* vtbl = *reinterpret_cast<void***>(tabCraft);
                using SetActFn = void(__thiscall*)(void*, uint32_t);
                reinterpret_cast<SetActFn>(vtbl[0x150 / 4])(tabCraft, hide ? 0u : 1u);
                s_hidCraftTab = hide;
            }
        }
    }
    if (!wpFrame || !a.g_teamman || !IsSoloSandboxActiveInMatch()) {
        orig(wpFrame);
        return;
    }

    // Avoid nulling *g_teamman on the final off-screen close frame (state == 3 && x >= 700.0f)
    // where SetCraftingMode(false) runs.
    int32_t panelState = 0;
    std::memcpy(&panelState, static_cast<const uint8_t*>(wpFrame) + 0x320, sizeof(int32_t));
    bool safeToSuppress = (panelState != 3);
    if (!safeToSuppress) {
        auto** vt = *reinterpret_cast<void***>(wpFrame);
        auto getX = reinterpret_cast<WidgetGetXFn>(vt[0xA4 / 4]);
        safeToSuppress = (getX(wpFrame) < 700.0f);
    }

    if (!safeToSuppress) {
        orig(wpFrame);
        return;
    }

    auto* tmSlot = reinterpret_cast<void**>(a.g_teamman);
    void* savedTm = *tmSlot;
    *tmSlot = nullptr;
    orig(wpFrame);
    *tmSlot = savedTm;
}

bool InstallHooks(PatchCallSiteFn patchCallSite, PatchVtableEntryFn patchVtableEntry, PatchBytesFn patchBytes) {
    if (!patchVtableEntry) return false;
    const auto& a = projectwmd::addr::Get();
    const bool okRebound = (a.vt_worm_rebound && a.fn_worm_rebound_orig)
        ? patchVtableEntry(a.vt_worm_rebound, a.fn_worm_rebound_orig, reinterpret_cast<void*>(&Hook_Worm_Rebound))
        : false;
    const bool okTickSim = (a.vt_taskman_ticksim && a.fn_taskman_ticksim_orig)
        ? patchVtableEntry(a.vt_taskman_ticksim, a.fn_taskman_ticksim_orig, reinterpret_cast<void*>(&Hook_TaskMan_TickSimulation))
        : false;
    const bool okSoloAiBlock = (patchCallSite && a.cs_lobby_start_getnum && a.fn_netsetup_getnum_orig)
        ? patchCallSite(a.cs_lobby_start_getnum, nullptr, reinterpret_cast<void*>(&Hook_LobbyStart_GetNumPlayers))
        : false;
    const bool okRoundEnd = (a.vt_roundender_upd && a.fn_roundender_upd_orig)
        ? patchVtableEntry(a.vt_roundender_upd, a.fn_roundender_upd_orig, reinterpret_cast<void*>(&Hook_BaseRoundEnder_LogicUpdate))
        : false;
    const bool okWsStart = (patchCallSite && a.cs_wormselect_start)
        ? patchCallSite(a.cs_wormselect_start, nullptr, reinterpret_cast<void*>(&Hook_WormSelectEnabled))
        : false;
    const bool okWsUpd = (patchCallSite && a.cs_wormselect_upd)
        ? patchCallSite(a.cs_wormselect_upd, nullptr, reinterpret_cast<void*>(&Hook_WormSelectEnabled))
        : false;
    const bool okInstCraft = (patchCallSite && a.cs_start_crafting && a.fn_crafttask_complete)
        ? patchCallSite(a.cs_start_crafting, nullptr, reinterpret_cast<void*>(&Hook_StartCraftingWeapon))
        : false;
    const bool okWpRender = (a.vt_wp_frame_render && a.fn_wp_frame_render_orig)
        ? patchVtableEntry(a.vt_wp_frame_render, a.fn_wp_frame_render_orig, reinterpret_cast<void*>(&Hook_WP_Frame_Render))
        : false;
    const bool okWalkSpd = (patchCallSite && a.cs_worm_walk_controls && a.fn_worm_walk_controls_orig)
        ? patchCallSite(a.cs_worm_walk_controls, nullptr, reinterpret_cast<void*>(&Hook_Worm_UpdateWalkControls))
        : false;
    const bool okWpTeam = (patchCallSite && a.cs_wp_get_user_team && a.fn_wp_get_user_team_orig)
        ? patchCallSite(a.cs_wp_get_user_team, nullptr, reinterpret_cast<void*>(&Hook_WP_GetUserTeam))
        : false;

    bool okEmptyLobby = false;
    bool okMinTeams   = false;
    bool okAlliance   = false;
    bool okAvatarFb   = false;
    if (patchBytes) {
        if (a.patch_lobby_auto_add_p1) {
            const uint8_t exp[6] = { 0x0F, 0x85, 0xD0, 0x00, 0x00, 0x00 };
            const uint8_t rep[6] = { 0xE9, 0xD1, 0x00, 0x00, 0x00, 0x90 };
            okEmptyLobby = patchBytes(a.patch_lobby_auto_add_p1, exp, rep, sizeof(exp));
        }
        if (a.patch_lobby_min_teams) {
            const uint8_t exp[3] = { 0x83, 0xFE, 0x01 };
            const uint8_t rep[3] = { 0x83, 0xFE, 0x00 };
            okMinTeams = patchBytes(a.patch_lobby_min_teams, exp, rep, sizeof(exp));
        }
        if (a.patch_lobby_alliance_jnz) {
            const uint8_t exp[2] = { 0x75, 0x1E };
            const uint8_t rep[2] = { 0xEB, 0x1E };
            okAlliance = patchBytes(a.patch_lobby_alliance_jnz, exp, rep, sizeof(exp));
        }
        if (a.patch_avatar_slot0_fb) {
            const uint8_t exp[5] = { 0xB8, 0x8D, 0x00, 0x00, 0x00 };
            const uint8_t rep[5] = { 0xB8, 0xB9, 0x01, 0x00, 0x00 };
            okAvatarFb = patchBytes(a.patch_avatar_slot0_fb, exp, rep, sizeof(exp));
        }
        if (a.patch_avatar_force_worm) {
            // NOP both JNZs in FUN_00752500 so Local Lobby & Scoreboard slots always use
            // native Worm portraits (0x1B9, 0x1B4..0x1B8) instead of Steam profile photos.
            const uint8_t exp1[2] = { 0x75, 0x38 };
            const uint8_t exp2[2] = { 0x75, 0x26 };
            const uint8_t nops[2] = { 0x90, 0x90 };
            bool ok1 = patchBytes(a.patch_avatar_force_worm + 11, exp1, nops, 2);
            bool ok2 = patchBytes(a.patch_avatar_force_worm + 29, exp2, nops, 2);
            okAvatarFb = okAvatarFb && ok1 && ok2;
        }
    }

    if (g_log) {
        g_log("[ProjectWMD Core] Hooks installed: WormRebound=%d WalkSpd=%d TickSim=%d PhysicsMan=%d LobbyFree=%d/%d/%d/%d AvatarFb=%d WpTeam=%d Sandbox=%d/%d/%d/%d/%d",
              okRebound ? 1 : 0, okWalkSpd ? 1 : 0, okTickSim ? 1 : 0, a.g_physicsman ? 1 : 0,
              okEmptyLobby ? 1 : 0, okMinTeams ? 1 : 0, okAlliance ? 1 : 0,
              okSoloAiBlock ? 1 : 0, okAvatarFb ? 1 : 0, okWpTeam ? 1 : 0,
              okRoundEnd ? 1 : 0, okWsStart ? 1 : 0, okWsUpd ? 1 : 0, okInstCraft ? 1 : 0, okWpRender ? 1 : 0);
    }
    return okRebound && okTickSim;
}

bool IsOnlineSafeMode() {
    static bool s_lastOnline = false;
    const bool online = IsCurrentMatchOnline();
    if (online != s_lastOnline) {
        s_lastOnline = online;
        if (g_log) {
            g_log("[ProjectWMD Core] OnlineSafeMode=%s (gameplay mods %s; visual mods active)",
                  online ? "ON" : "OFF",
                  online ? "disabled" : "enabled");
        }
    }
    return online;
}

bool IsSoloSandboxActive() {
    if (IsOnlineSafeMode()) return false;
    return IsSoloSandboxActiveInMatch();
}

void SetLobbySlot0IsCpu(bool isCpu) {
    g_lobbySlot0IsCpuFlag = isCpu;
}

void SetSandboxModeSelected(bool selected) {
    g_sandboxModeSelected = selected;
}

void OnRightMouseUp() {
    g_rmbUpTimeMs.store(GetTickCount(), std::memory_order_relaxed);
    g_rmbUpPending.store(true, std::memory_order_release);
}

void OnTurnLogicTick(void* turnLogic) {
    const auto& a = projectwmd::addr::Get();
    // Fallback for local hotseat turns where native key 0x6A stops firing on Turn 2+:
    // if WM_RBUTTONUP occurred and native Hook_WP_GetUserTeam didn't handle it within 35ms,
    // inject cmd=0x19 into HudScene so cIP2_WP_Frame::Open/Close runs natively for activeTeam.
    if (g_rmbUpPending.load(std::memory_order_acquire)) {
        const uint32_t rmbMs = g_rmbUpTimeMs.load(std::memory_order_relaxed);
        const uint32_t natMs = g_wpLastNativeOpenMs.load(std::memory_order_relaxed);
        if (natMs >= rmbMs) {
            g_rmbUpPending.store(false, std::memory_order_relaxed);
        } else if (GetTickCount() - rmbMs >= 35u) {
            g_rmbUpPending.store(false, std::memory_order_relaxed);
            if (!IsCurrentMatchOnline() && a.dg_last_cmd && a.dg_hud_state && a.fn_dg_gate && a.fn_dg_flagobj && a.g_turnstats) {
                void* ts = *reinterpret_cast<void* const*>(a.g_turnstats);
                int32_t activeTeam = -1;
                if (ts) std::memcpy(&activeTeam, static_cast<const uint8_t*>(ts) + 0x40, sizeof(int32_t));
                const int hud = *reinterpret_cast<const int*>(a.dg_hud_state);
                using GateFn = uint8_t(__fastcall*)(void*);
                using FlagObjFn = uint8_t*(__cdecl*)();
                const uint8_t g1 = reinterpret_cast<GateFn>(a.fn_dg_gate)(reinterpret_cast<void*>(a.dg_gate_obj));
                uint8_t* fo = reinterpret_cast<FlagObjFn>(a.fn_dg_flagobj)();
                const uint8_t f3f = fo ? fo[0x3F] : 1;
                if (hud != 0 && hud != 1 && g1 == 0 && f3f == 0 &&
                    activeTeam >= 0 && activeTeam < kMaxTeams && !IsTeamAi(activeTeam)) {
                    if (a.g_wp_opened_team) {
                        auto* opened = reinterpret_cast<int32_t*>(a.g_wp_opened_team);
                        if (*opened != -1 && *opened != activeTeam) *opened = -1;
                    }
                    *reinterpret_cast<int32_t*>(a.dg_last_cmd) = 0x19;
                }
            }
        }
    }
    if (!turnLogic || (!g_soloSandboxRequested && !g_sandboxModeSelected)) {
        if (a.resolved && a.g_disable_weapons_end_turn) {
            *reinterpret_cast<uint8_t*>(a.g_disable_weapons_end_turn) = 0u;
        }
        return;
    }
    int aliveWorms = 0;
    int activeTeams = 0;
    if (!IsSoloSandboxActiveInMatch(&aliveWorms, &activeTeams)) {
        if (a.resolved && a.g_disable_weapons_end_turn) {
            *reinterpret_cast<uint8_t*>(a.g_disable_weapons_end_turn) = 0u;
        }
        return;
    }

    void* teamMan = a.g_teamman ? *reinterpret_cast<void* const*>(a.g_teamman) : nullptr;
    if (!teamMan) return;

    // Determine whether the active turn belongs to a human player (vs AI in multi-team Sandbox).
    // During an AI turn, allow normal turn end & timer so AI never soft-locks!
    bool isHumanTurn = true;
    void* turnStats = a.g_turnstats ? *reinterpret_cast<void* const*>(a.g_turnstats) : nullptr;
    if (activeTeams > 1 && turnStats) {
        int32_t activeTeam = -1;
        std::memcpy(&activeTeam, static_cast<const uint8_t*>(turnStats) + 0x40, sizeof(int32_t));
        if (activeTeam >= 0 && activeTeam < kMaxTeams) {
            isHumanTurn = !IsTeamAi(activeTeam);
        }
    }

    // 0. Keep native MatchSpec::DisableWeaponsEndTurn = 1 on human turns (0 on AI turns)
    if (a.g_disable_weapons_end_turn) {
        *reinterpret_cast<uint8_t*>(a.g_disable_weapons_end_turn) = isHumanTurn ? 1u : 0u;
    }

    // 1. Pin turn timer at 99.0s while in kMainState_InTurn (10) on human turns
    auto* tl = static_cast<uint8_t*>(turnLogic);
    int32_t mainState = 0;
    std::memcpy(&mainState, tl + 0x48, sizeof(int32_t));
    if (isHumanTurn && mainState == 10 && turnStats && a.g_xor_key) {
        const uint32_t key = *reinterpret_cast<const uint32_t*>(a.g_xor_key);
        const float pinSec = 99.0f;
        uint32_t bits = 0;
        std::memcpy(&bits, &pinSec, sizeof(uint32_t));
        const uint32_t enc = bits ^ key;
        std::memcpy(static_cast<uint8_t*>(turnStats) + 0x3C, &enc, sizeof(uint32_t));
    }

    // 2. Grant infinite ammo & 0 delay on match start and periodically keep arsenal topped up
    if (teamMan != g_soloLastTeamMan) {
        g_soloLastTeamMan = teamMan;
        g_soloToastShown  = false;
        g_soloTickCounter = 0;
        GrantSandboxInfiniteArsenal(teamMan);
        if (g_log) {
            g_log("[Sandbox] Active! (teams=%d) Infinite turn timer, infinite weapons & free worm switching enabled.",
                  activeTeams);
        }
    } else if ((++g_soloTickCounter & 31u) == 0u) {
        GrantSandboxInfiniteArsenal(teamMan);
    }

    if (!g_soloToastShown && g_soloTickCounter >= 30 && g_toast) {
        g_soloToastShown = true;
        g_toast("SANDBOX — Infinite Ammo & No Timer", true);
    }
}

bool IsUnlockAllRewardsEnabled() {
    const ModEntry* core = FindCoreMod();
    return core ? IsBoolEnabled(core->GetSettingValue("unlock_all_rewards")) : false;
}

int GetFastForwardMultiplier() {
    if (IsOnlineSafeMode()) return 1;
    const ModEntry* core = FindCoreMod();
    if (!core) return 1;

    const std::string v = core->GetSettingValue("fast_forward");
    int mult = 1;
    if (v == "2x")      mult = 2;
    else if (v == "3x") mult = 3;
    else if (v == "4x") mult = 4;
    if (mult <= 1) return 1;

    if (!IsGameWindowFocused() || !IsMatchActive()) return 1;

    const bool held = ((GetAsyncKeyState('F') & 0x8000) != 0) ||
                      ((GetAsyncKeyState(VK_RSHIFT) & 0x8000) != 0);
    return held ? mult : 1;
}

int ScaleIncomingDamage(int damage) {
    if (damage <= 0 || IsOnlineSafeMode()) return damage;
    const float mult = GetDamageMult();
    if (std::fabs(mult - 1.0f) < 0.01f) return damage;
    const int scaled = static_cast<int>(std::lround(static_cast<float>(damage) * mult));
    return std::max(1, scaled);
}

void SyncExtendedSchemePhysics() {
    SyncActiveSchemeFromEngine();
    const auto& a = projectwmd::addr::Get();
    if (!a.resolved || !a.g_physicsman) return;

    void* physMan = *reinterpret_cast<void* const*>(a.g_physicsman);
    if (!physMan) {
        g_lastPhysMan = nullptr;
        g_physBaselineValid = false;
        return;
    }

    auto* bytes = static_cast<uint8_t*>(physMan);
    float curGrav = 0.0f;
    float curWind = 0.0f;
    std::memcpy(&curGrav, bytes + OFF_PHYS_GRAVITY,  sizeof(float));
    std::memcpy(&curWind, bytes + OFF_PHYS_MAX_WIND, sizeof(float));

    // New PhysicsMan instance (new match) -> capture vanilla WorldGravity & WorldMaxWind once initialized
    if (physMan != g_lastPhysMan || !g_physBaselineValid) {
        if (!std::isfinite(curGrav) || std::fabs(curGrav) < 1e-4f) {
            return; // wait until PhysicsMan::Initialize populates WorldGravity
        }
        g_lastPhysMan       = physMan;
        g_baseGravity       = curGrav;
        g_baseMaxWind       = curWind;
        g_lastGravMult      = 1.0f;
        g_lastWindMult      = 1.0f;
        g_physBaselineValid = true;
    }

    const float targetGravMult = IsOnlineSafeMode() ? 1.0f : GetGravityMult();
    const float targetWindMult = IsOnlineSafeMode() ? 1.0f : GetWindMult();

    const float desiredGrav = g_baseGravity * targetGravMult;
    const float desiredWind = g_baseMaxWind * targetWindMult;

    if (std::fabs(curGrav - desiredGrav) > 1e-4f) {
        std::memcpy(bytes + OFF_PHYS_GRAVITY, &desiredGrav, sizeof(float));
        if (std::fabs(targetGravMult - g_lastGravMult) > 0.01f && g_log) {
            g_log("[ProjectWMD Core] Custom Gravity -> %.2fx (%.3f -> %.3f)", targetGravMult, g_baseGravity, desiredGrav);
        }
        g_lastGravMult = targetGravMult;
    }

    if (std::fabs(curWind - desiredWind) > 1e-4f) {
        std::memcpy(bytes + OFF_PHYS_MAX_WIND, &desiredWind, sizeof(float));
        if (std::fabs(targetWindMult - g_lastWindMult) > 0.01f && g_log) {
            g_log("[ProjectWMD Core] Wind Multiplier -> %.2fx (%.3f -> %.3f)", targetWindMult, g_baseMaxWind, desiredWind);
        }
        g_lastWindMult = targetWindMult;
    }
}

void SyncUnlockAllRewards() {
    if (!g_registry) return;

    if (!ADDR_REWARDSMAN_SINGLETON) return;
    void* rewardsMan = *reinterpret_cast<void* const*>(ADDR_REWARDSMAN_SINGLETON);
    if (!rewardsMan) return;

    const bool wantUnlock = IsUnlockAllRewardsEnabled();
    const uint32_t rev = g_registry->Revision();
    if (g_hasAppliedOnce && wantUnlock == g_lastAppliedEnable && rev == g_lastRevision) {
        return;
    }

    auto* rmBytes = static_cast<uint8_t*>(rewardsMan);
    int totalEntries = 0;
    int modifiedCount = 0;

    for (int cat = 0; cat < kRewardCategoryCount; ++cat) {
        void** vecBegin = nullptr;
        void** vecEnd   = nullptr;
        std::memcpy(&vecBegin, rmBytes + OFF_REWARDS_VECTORS + static_cast<size_t>(cat) * 0x0C + 0x00, sizeof(void**));
        std::memcpy(&vecEnd,   rmBytes + OFF_REWARDS_VECTORS + static_cast<size_t>(cat) * 0x0C + 0x04, sizeof(void**));

        if (!vecBegin || !vecEnd || vecEnd < vecBegin) continue;
        const size_t n = static_cast<size_t>(vecEnd - vecBegin);
        if (n > 4096) continue; // sanity guard

        for (size_t i = 0; i < n; ++i) {
            void* entry = vecBegin[i];
            if (!entry) continue;
            auto* eb = static_cast<uint8_t*>(entry);
            ++totalEntries;

            if (g_origUnlocked.find(entry) == g_origUnlocked.end()) {
                g_origUnlocked[entry] = eb[OFF_ENTRY_UNLOCKED];
            }

            if (wantUnlock) {
                if (eb[OFF_ENTRY_UNLOCKED] == 0) {
                    eb[OFF_ENTRY_UNLOCKED] = 1;
                    ++modifiedCount;
                }
                eb[OFF_ENTRY_SEEN] = 1;
            } else {
                const uint8_t origVal = g_origUnlocked[entry];
                if (eb[OFF_ENTRY_UNLOCKED] != origVal) {
                    eb[OFF_ENTRY_UNLOCKED] = origVal;
                    ++modifiedCount;
                }
            }
        }
    }

    if (totalEntries > 0) {
        g_hasAppliedOnce = true;
        g_lastAppliedEnable = wantUnlock;
        g_lastRevision = rev;
        if (g_log) {
            g_log("[ProjectWMD Core] UnlockAllRewards=%s (total=%d, modified=%d)",
                  wantUnlock ? "ON" : "OFF", totalEntries, modifiedCount);
        }
    }
}

} // namespace core_qol
} // namespace projectwmd
