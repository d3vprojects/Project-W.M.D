#include "core/lua_runtime.h"

#include "core/addresses.h"
#include "core/mod_registry.h"
#include "core/mode_registry.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
}

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

namespace projectwmd {
namespace lua_runtime {

namespace {

// ============================================================================
// Ghidra-Verified TeamLogic / TurnStats Addresses (Win32 x86, base 0x00400000)
// ============================================================================
#define ADDR_TEAMMAN_SINGLETON   (projectwmd::addr::Get().g_teamman)
#define ADDR_TURNSTATS_SINGLETON (projectwmd::addr::Get().g_turnstats)
#define ADDR_XOR_KEY             (projectwmd::addr::Get().g_xor_key)

constexpr size_t OFF_TM_TEAMDATA       = 0x6C;
constexpr size_t kDefaultTeamDataBytes = 0x698;
constexpr size_t kMaxTeamDataBytes     = 0x1000;
constexpr int    kMaxTeams             = 6;
constexpr int    kEquipCount           = 0x84;
constexpr size_t OFF_TD_WORM_CNT       = 0x04;
constexpr size_t OFF_TD_ALIVE_ARR      = 0xC8;
constexpr size_t OFF_TD_SURRENDER      = 0x15C;
constexpr size_t OFF_TD_AMMO_ARR       = 0x15D;
constexpr size_t OFF_TD_DELAY_ARR      = 0x1E1;
constexpr size_t OFF_TM_DIRTY_BASE     = 0x291C;

struct WeaponNameEntry {
    int id;
    const char* name;
};

constexpr WeaponNameEntry kWeaponTable[] = {
    {  0, "Bazooka" },
    {  1, "Grenade" },
    {  2, "ClusterBomb" },
    {  3, "BananaBomb" },
    {  4, "HolyHandGrenade" },
    {  5, "Shotgun" },
    {  6, "Uzi" },
    { 10, "FirePunch" },
    { 11, "BaseballBat" },
    { 12, "Prod" },
    { 15, "Dynamite" },
    { 16, "Mine" },
    { 17, "Sheep" },
    { 22, "HomingMissile" },
    { 39, "Nothing" },
    { 40, "GoldenBazooka" },
    { 41, "SilverGrenade" },
};

struct EventListener {
    std::string modId;
    int funcRef = LUA_NOREF;
};

lua_State*          g_L       = nullptr;
const ModRegistry*  g_mods    = nullptr;
ModeRegistry*       g_modes   = nullptr;
LogFn               g_log     = nullptr;
HostCallbacks       g_cbs     = {};
int                 g_loadedScripts = 0;

std::unordered_map<std::string, std::vector<EventListener>> g_listeners;

// Match state for event bus & rule arbitrators
bool     g_inMatch        = false;
int      g_prevAlive[kMaxTeams] = {};
uint32_t g_tickCounter    = 0;
bool     g_cratesBlocked  = false;
bool     g_craftBlocked   = false;

std::string NormalizeKey(const char* s) {
    std::string out;
    if (!s) return out;
    for (; *s; ++s) {
        if (*s == ' ' || *s == '_' || *s == '-') continue;
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(*s))));
    }
    return out;
}

int ResolveWeaponId(lua_State* L, int argIdx) {
    if (lua_isinteger(L, argIdx)) {
        int id = static_cast<int>(lua_tointeger(L, argIdx));
        return (id >= 0 && id < kEquipCount) ? id : -1;
    }
    const char* name = lua_tostring(L, argIdx);
    if (!name) return -1;
    std::string norm = NormalizeKey(name);
    for (const auto& entry : kWeaponTable) {
        if (NormalizeKey(entry.name) == norm) {
            return entry.id;
        }
    }
    return -1;
}

const char* WeaponIdToName(int id) {
    for (const auto& entry : kWeaponTable) {
        if (entry.id == id) return entry.name;
    }
    return "Unknown";
}

const ModEntry* FindModById(const std::string& modId) {
    if (!g_mods) return nullptr;
    const int n = g_mods->Count();
    for (int i = 0; i < n; ++i) {
        const ModEntry* e = g_mods->Get(i);
        if (e && e->id == modId) return e;
    }
    return nullptr;
}

bool IsModEnabled(const std::string& modId) {
    const ModEntry* e = FindModById(modId);
    return e && (e->locked || e->enabled);
}

bool IsBoolStrEnabled(const std::string& val) {
    return val != "false" && val != "FALSE" && val != "OFF" && val != "Off" && val != "off" && val != "0" && !val.empty();
}

void* GetTeamMan() {
    return *reinterpret_cast<void* const*>(ADDR_TEAMMAN_SINGLETON);
}

int GetActiveTeamIndex() {
    void* turnStats = *reinterpret_cast<void* const*>(ADDR_TURNSTATS_SINGLETON);
    if (!turnStats) return -1;
    int32_t active = -1;
    std::memcpy(&active, static_cast<const uint8_t*>(turnStats) + 0x40, sizeof(int32_t));
    return (active >= 0 && active < kMaxTeams) ? active : -1;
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

// ============================================================================
// Lua C API Bindings (upvalue 1 = modId string for per-mod functions)
// ============================================================================
const char* UpvalModId(lua_State* L) {
    const char* s = lua_tostring(L, lua_upvalueindex(1));
    return s ? s : "unknown";
}

int L_Log(lua_State* L) {
    const char* modId = UpvalModId(L);
    const char* msg = luaL_checkstring(L, 1);
    if (g_log) {
        g_log("[Lua:%s] %s", modId, msg);
    }
    return 0;
}

int L_IsEnabled(lua_State* L) {
    lua_pushboolean(L, IsModEnabled(UpvalModId(L)) ? 1 : 0);
    return 1;
}

int L_GetSetting(lua_State* L) {
    const char* key = luaL_checkstring(L, 1);
    const ModEntry* m = FindModById(UpvalModId(L));
    std::string val = m ? m->GetSettingValue(key) : std::string();
    lua_pushlstring(L, val.c_str(), val.size());
    return 1;
}

int L_GetBool(lua_State* L) {
    const char* key = luaL_checkstring(L, 1);
    const ModEntry* m = FindModById(UpvalModId(L));
    std::string val = m ? m->GetSettingValue(key) : std::string();
    lua_pushboolean(L, IsBoolStrEnabled(val) ? 1 : 0);
    return 1;
}

int L_RegisterMode(lua_State* L) {
    const char* modeId = luaL_checkstring(L, 1);
    const char* name   = luaL_checkstring(L, 2);
    const char* desc   = luaL_optstring(L, 3, "");
    const char* modId  = UpvalModId(L);
    if (g_modes) {
        g_modes->RegisterMode(modeId, name, modId, desc);
        if (g_log) {
            g_log("[Lua:%s] Registered Game Mode '%s' (%s)", modId, name, modeId);
        }
    }
    return 0;
}

int L_GetActiveMode(lua_State* L) {
    std::string active = g_modes ? g_modes->GetActiveModeId() : "standard";
    lua_pushlstring(L, active.c_str(), active.size());
    return 1;
}

int L_On(lua_State* L) {
    const char* eventName = luaL_checkstring(L, 1);
    luaL_checktype(L, 2, LUA_TFUNCTION);
    lua_pushvalue(L, 2);
    int ref = luaL_ref(L, LUA_REGISTRYINDEX);
    g_listeners[eventName].push_back({ UpvalModId(L), ref });
    return 0;
}

// --- wmd.weapon.* ---
int L_WeaponId(lua_State* L) {
    lua_pushinteger(L, ResolveWeaponId(L, 1));
    return 1;
}

int L_WeaponName(lua_State* L) {
    int id = static_cast<int>(luaL_checkinteger(L, 1));
    lua_pushstring(L, WeaponIdToName(id));
    return 1;
}

// --- wmd.team.* ---
int L_TeamGetActive(lua_State* L) {
    lua_pushinteger(L, GetActiveTeamIndex());
    return 1;
}

int L_TeamGetAlive(lua_State* L) {
    int teamIdx = static_cast<int>(luaL_checkinteger(L, 1));
    void* tm = GetTeamMan();
    if (!tm || teamIdx < 0 || teamIdx >= kMaxTeams) {
        lua_pushinteger(L, 0);
        return 1;
    }
    uint8_t td[kMaxTeamDataBytes];
    ReadTeamData(tm, teamIdx, td);
    lua_pushinteger(L, CountAliveWorms(td));
    return 1;
}

int L_TeamGetAmmo(lua_State* L) {
    int teamIdx = static_cast<int>(luaL_checkinteger(L, 1));
    int wepId   = ResolveWeaponId(L, 2);
    void* tm    = GetTeamMan();
    if (!tm || teamIdx < 0 || teamIdx >= kMaxTeams || wepId < 0) {
        lua_pushinteger(L, 0);
        return 1;
    }
    uint8_t td[kMaxTeamDataBytes];
    ReadTeamData(tm, teamIdx, td);
    lua_pushinteger(L, td[OFF_TD_AMMO_ARR + wepId]);
    return 1;
}

int L_TeamSetAmmo(lua_State* L) {
    int teamIdx = static_cast<int>(luaL_checkinteger(L, 1));
    int wepId   = ResolveWeaponId(L, 2);
    int amount  = std::clamp(static_cast<int>(luaL_checkinteger(L, 3)), 0, 255);
    int delay   = std::clamp(static_cast<int>(luaL_optinteger(L, 4, 0)), 0, 255);
    void* tm    = GetTeamMan();
    if (!tm || teamIdx < 0 || teamIdx >= kMaxTeams || wepId < 0) return 0;

    uint8_t td[kMaxTeamDataBytes];
    ReadTeamData(tm, teamIdx, td);
    td[OFF_TD_AMMO_ARR + wepId]  = static_cast<uint8_t>(amount);
    td[OFF_TD_DELAY_ARR + wepId] = static_cast<uint8_t>(delay);
    WriteTeamData(tm, teamIdx, td);
    static_cast<uint8_t*>(tm)[GetDirtyArrayOffset() + static_cast<size_t>(teamIdx) * kEquipCount + static_cast<size_t>(wepId)] = 1;
    return 0;
}

int L_TeamSetOnlyWeapon(lua_State* L) {
    int teamIdx = static_cast<int>(luaL_checkinteger(L, 1));
    int wepId   = ResolveWeaponId(L, 2);
    int amount  = std::clamp(static_cast<int>(luaL_optinteger(L, 3, 255)), 0, 255);
    void* tm    = GetTeamMan();
    if (!tm || teamIdx < 0 || teamIdx >= kMaxTeams || wepId < 0) return 0;

    uint8_t td[kMaxTeamDataBytes];
    ReadTeamData(tm, teamIdx, td);
    for (int id = 0; id < kEquipCount; ++id) {
        td[OFF_TD_AMMO_ARR + id]  = (id == wepId) ? static_cast<uint8_t>(amount) : 0u;
        td[OFF_TD_DELAY_ARR + id] = 0u;
    }
    WriteTeamData(tm, teamIdx, td);
    std::memset(static_cast<uint8_t*>(tm) + GetDirtyArrayOffset() + static_cast<size_t>(teamIdx) * kEquipCount, 1, kEquipCount);
    return 0;
}

int L_TeamClearInventory(lua_State* L) {
    int teamIdx = static_cast<int>(luaL_checkinteger(L, 1));
    void* tm    = GetTeamMan();
    if (!tm || teamIdx < 0 || teamIdx >= kMaxTeams) return 0;

    uint8_t td[kMaxTeamDataBytes];
    ReadTeamData(tm, teamIdx, td);
    std::memset(td + OFF_TD_AMMO_ARR, 0, kEquipCount);
    std::memset(td + OFF_TD_DELAY_ARR, 0, kEquipCount);
    WriteTeamData(tm, teamIdx, td);
    std::memset(static_cast<uint8_t*>(tm) + GetDirtyArrayOffset() + static_cast<size_t>(teamIdx) * kEquipCount, 1, kEquipCount);
    return 0;
}

int L_TeamForceWin(lua_State* L) {
    int winner = static_cast<int>(luaL_checkinteger(L, 1));
    void* tm   = GetTeamMan();
    if (!tm || winner < 0 || winner >= kMaxTeams) return 0;

    for (int t = 0; t < kMaxTeams; ++t) {
        if (t == winner) continue;
        uint8_t td[kMaxTeamDataBytes];
        ReadTeamData(tm, t, td);
        if (CountAliveWorms(td) > 0) {
            td[OFF_TD_SURRENDER] = 1;
            WriteTeamData(tm, t, td);
        }
    }
    return 0;
}

// --- wmd.rules.* ---
int L_RulesSetCrates(lua_State* L) {
    g_cratesBlocked = (lua_toboolean(L, 1) == 0);
    return 0;
}

int L_RulesSetCrafting(lua_State* L) {
    g_craftBlocked = (lua_toboolean(L, 1) == 0);
    return 0;
}

// --- wmd.camera.* ---
int L_CameraAddTrauma(lua_State* L) {
    float amount = static_cast<float>(luaL_checknumber(L, 1));
    if (g_cbs.addTrauma) {
        g_cbs.addTrauma(amount);
    }
    return 0;
}

// --- wmd.time.* ---
int L_TimeHitstop(lua_State* L) {
    float freezeSec = static_cast<float>(luaL_optnumber(L, 1, 0.06));
    float slowScale = static_cast<float>(luaL_optnumber(L, 2, 0.25));
    float slowSec   = static_cast<float>(luaL_optnumber(L, 3, 0.45));
    if (g_cbs.triggerHitstop) {
        g_cbs.triggerHitstop(freezeSec, slowScale, slowSec);
    }
    return 0;
}

// --- wmd.toast(text [, immediate]) ---
int L_Toast(lua_State* L) {
    const char* text = luaL_checkstring(L, 1);
    const bool immediate = (lua_gettop(L) >= 2) ? (lua_toboolean(L, 2) != 0) : true;
    if (g_cbs.showToast && text && text[0]) {
        g_cbs.showToast(text, immediate);
    }
    return 0;
}

void PushModScopedFn(lua_State* L, const char* modId, lua_CFunction fn) {
    lua_pushstring(L, modId);
    lua_pushcclosure(L, fn, 1);
}

void PushWmdTableForMod(lua_State* L, const std::string& modId) {
    lua_newtable(L);

    lua_pushlstring(L, modId.c_str(), modId.size());
    lua_setfield(L, -2, "mod_id");

    PushModScopedFn(L, modId.c_str(), L_Log);          lua_setfield(L, -2, "log");
    PushModScopedFn(L, modId.c_str(), L_IsEnabled);    lua_setfield(L, -2, "is_enabled");
    PushModScopedFn(L, modId.c_str(), L_GetSetting);   lua_setfield(L, -2, "get_setting");
    PushModScopedFn(L, modId.c_str(), L_GetBool);      lua_setfield(L, -2, "get_bool");
    PushModScopedFn(L, modId.c_str(), L_RegisterMode); lua_setfield(L, -2, "register_mode");
    PushModScopedFn(L, modId.c_str(), L_GetActiveMode);lua_setfield(L, -2, "get_active_mode");
    PushModScopedFn(L, modId.c_str(), L_On);           lua_setfield(L, -2, "on");
    lua_pushcfunction(L, L_Toast);                     lua_setfield(L, -2, "toast");

    // wmd.weapon
    lua_newtable(L);
    lua_pushcfunction(L, L_WeaponId);   lua_setfield(L, -2, "id");
    lua_pushcfunction(L, L_WeaponName); lua_setfield(L, -2, "name");
    lua_setfield(L, -2, "weapon");

    // wmd.team
    lua_newtable(L);
    lua_pushcfunction(L, L_TeamGetActive);      lua_setfield(L, -2, "get_active");
    lua_pushcfunction(L, L_TeamGetAlive);       lua_setfield(L, -2, "get_alive");
    lua_pushcfunction(L, L_TeamGetAmmo);        lua_setfield(L, -2, "get_ammo");
    lua_pushcfunction(L, L_TeamSetAmmo);        lua_setfield(L, -2, "set_ammo");
    lua_pushcfunction(L, L_TeamSetOnlyWeapon);  lua_setfield(L, -2, "set_only_weapon");
    lua_pushcfunction(L, L_TeamClearInventory); lua_setfield(L, -2, "clear_inventory");
    lua_pushcfunction(L, L_TeamForceWin);       lua_setfield(L, -2, "force_win");
    lua_setfield(L, -2, "team");

    // wmd.rules
    lua_newtable(L);
    lua_pushcfunction(L, L_RulesSetCrates);   lua_setfield(L, -2, "set_crates_enabled");
    lua_pushcfunction(L, L_RulesSetCrafting); lua_setfield(L, -2, "set_crafting_enabled");
    lua_setfield(L, -2, "rules");

    // wmd.camera
    lua_newtable(L);
    lua_pushcfunction(L, L_CameraAddTrauma); lua_setfield(L, -2, "add_trauma");
    lua_setfield(L, -2, "camera");

    // wmd.time
    lua_newtable(L);
    lua_pushcfunction(L, L_TimeHitstop); lua_setfield(L, -2, "hitstop");
    lua_setfield(L, -2, "time");
}

void PushSandboxedEnv(lua_State* L, const std::string& modId) {
    lua_newtable(L); // env

    // Copy safe base globals
    static constexpr const char* kSafeGlobals[] = {
        "assert", "error", "ipairs", "next", "pairs", "pcall", "select",
        "tonumber", "tostring", "type", "xpcall", "math", "string", "table", "utf8"
    };
    for (const char* name : kSafeGlobals) {
        lua_getglobal(L, name);
        lua_setfield(L, -2, name);
    }

    PushWmdTableForMod(L, modId);
    lua_setfield(L, -2, "wmd");
}

template <typename PushArgFn>
void FireEvent(const char* eventName, PushArgFn&& pushPayload) {
    if (!g_L) return;
    auto it = g_listeners.find(eventName);
    if (it == g_listeners.end() || it->second.empty()) return;

    for (const auto& listener : it->second) {
        if (!IsModEnabled(listener.modId)) continue;
        lua_rawgeti(g_L, LUA_REGISTRYINDEX, listener.funcRef);
        pushPayload(g_L);
        if (lua_pcall(g_L, 1, 0, 0) != LUA_OK) {
            const char* err = lua_tostring(g_L, -1);
            if (g_log) {
                g_log("[Lua:%s] ERROR in '%s': %s", listener.modId.c_str(), eventName, err ? err : "?");
            }
            lua_pop(g_L, 1);
        }
    }
}

void LoadModScript(const ModEntry& mod) {
    if (!g_L || mod.folderPath.empty()) return;
    std::string scriptPath = mod.folderPath + "\\mod.lua";
    FILE* f = fopen(scriptPath.c_str(), "rb");
    if (!f) return;
    fclose(f);

    if (luaL_loadfile(g_L, scriptPath.c_str()) != LUA_OK) {
        const char* err = lua_tostring(g_L, -1);
        if (g_log) {
            g_log("[Lua:%s] SYNTAX ERROR in %s: %s", mod.id.c_str(), scriptPath.c_str(), err ? err : "?");
        }
        lua_pop(g_L, 1);
        return;
    }

    PushSandboxedEnv(g_L, mod.id);
    lua_setupvalue(g_L, -2, 1); // set _ENV

    if (lua_pcall(g_L, 0, 0, 0) != LUA_OK) {
        const char* err = lua_tostring(g_L, -1);
        if (g_log) {
            g_log("[Lua:%s] INIT ERROR in %s: %s", mod.id.c_str(), scriptPath.c_str(), err ? err : "?");
        }
        lua_pop(g_L, 1);
        return;
    }

    ++g_loadedScripts;
    if (g_log) {
        g_log("[Lua] Loaded script: %s (mod='%s')", scriptPath.c_str(), mod.id.c_str());
    }
}

} // namespace

void Init(const ModRegistry* mods, ModeRegistry* modes, LogFn logFn, const HostCallbacks& cbs) {
    Shutdown();
    g_mods  = mods;
    g_modes = modes;
    g_log   = logFn;
    g_cbs   = cbs;
    g_loadedScripts = 0;

    g_L = luaL_newstate();
    if (!g_L) {
        if (g_log) g_log("[Lua] ERROR: Failed to allocate Lua 5.4 VM!");
        return;
    }

    // Open safe standard libraries only (no io/os/package/debug)
    luaL_requiref(g_L, "_G", luaopen_base, 1); lua_pop(g_L, 1);
    luaL_requiref(g_L, LUA_TABLIBNAME, luaopen_table, 1); lua_pop(g_L, 1);
    luaL_requiref(g_L, LUA_STRLIBNAME, luaopen_string, 1); lua_pop(g_L, 1);
    luaL_requiref(g_L, LUA_MATHLIBNAME, luaopen_math, 1); lua_pop(g_L, 1);
    luaL_requiref(g_L, LUA_UTF8LIBNAME, luaopen_utf8, 1); lua_pop(g_L, 1);

    if (g_mods) {
        const int n = g_mods->Count();
        for (int i = 0; i < n; ++i) {
            const ModEntry* e = g_mods->Get(i);
            if (e) LoadModScript(*e);
        }
    }

    if (g_log) {
        g_log("[Lua] Runtime ready (Lua 5.4.7, scripts=%d)", g_loadedScripts);
    }
}

void Shutdown() {
    g_listeners.clear();
    if (g_L) {
        lua_close(g_L);
        g_L = nullptr;
    }
    g_inMatch = false;
    g_cratesBlocked = false;
    g_craftBlocked  = false;
    g_loadedScripts = 0;
}

void OnTurnLogicTick() {
    if (!g_L || g_loadedScripts == 0) return;

    void* tm = GetTeamMan();
    if (!tm) {
        if (g_inMatch) {
            g_inMatch = false;
            g_cratesBlocked = false;
            g_craftBlocked  = false;
        }
        return;
    }

    ++g_tickCounter;
    int alive[kMaxTeams] = {};
    int teamsAlive = 0;
    int lastAliveTeam = -1;
    for (int t = 0; t < kMaxTeams; ++t) {
        uint8_t td[kMaxTeamDataBytes];
        ReadTeamData(tm, t, td);
        alive[t] = CountAliveWorms(td);
        if (alive[t] > 0) {
            ++teamsAlive;
            lastAliveTeam = t;
        }
    }

    if (!g_inMatch) {
        if (teamsAlive >= 2) {
            g_inMatch = true;
            g_cratesBlocked = false;
            g_craftBlocked  = false;
            for (int t = 0; t < kMaxTeams; ++t) g_prevAlive[t] = alive[t];

            FireEvent("match_start", [&](lua_State* L) {
                lua_newtable(L);
                lua_pushinteger(L, teamsAlive);
                lua_setfield(L, -2, "teams_alive");
            });
        }
        return;
    }

    if (teamsAlive <= 1) {
        g_inMatch = false;
        g_cratesBlocked = false;
        g_craftBlocked  = false;
        FireEvent("match_end", [&](lua_State* L) {
            lua_newtable(L);
            lua_pushinteger(L, lastAliveTeam);
            lua_setfield(L, -2, "winner_team");
        });
        return;
    }

    const int activeTeam = GetActiveTeamIndex();
    if (activeTeam >= 0) {
        for (int t = 0; t < kMaxTeams; ++t) {
            if (alive[t] < g_prevAlive[t]) {
                const int kills = g_prevAlive[t] - alive[t];
                FireEvent("worm_kill", [&](lua_State* L) {
                    lua_newtable(L);
                    lua_pushinteger(L, activeTeam); lua_setfield(L, -2, "killer_team");
                    lua_pushinteger(L, t);          lua_setfield(L, -2, "victim_team");
                    lua_pushinteger(L, kills);      lua_setfield(L, -2, "kills");
                });
            }
        }
    }

    for (int t = 0; t < kMaxTeams; ++t) g_prevAlive[t] = alive[t];

    FireEvent("turn_tick", [&](lua_State* L) {
        lua_newtable(L);
        lua_pushinteger(L, activeTeam);     lua_setfield(L, -2, "active_team");
        lua_pushinteger(L, g_tickCounter);  lua_setfield(L, -2, "tick");
    });
}

void DispatchExplosion(float x, float y, float radius, float damage, float pushForce) {
    if (!g_L || g_loadedScripts == 0) return;
    FireEvent("explosion", [&](lua_State* L) {
        lua_newtable(L);
        lua_pushnumber(L, x);         lua_setfield(L, -2, "x");
        lua_pushnumber(L, y);         lua_setfield(L, -2, "y");
        lua_pushnumber(L, radius);    lua_setfield(L, -2, "radius");
        lua_pushnumber(L, damage);    lua_setfield(L, -2, "damage");
        lua_pushnumber(L, pushForce); lua_setfield(L, -2, "push_force");
    });
}

void DispatchWormDamage(int damage, bool isLethal) {
    if (!g_L || g_loadedScripts == 0) return;
    const int activeTeam = GetActiveTeamIndex();
    FireEvent("worm_damage", [&](lua_State* L) {
        lua_newtable(L);
        lua_pushinteger(L, damage);        lua_setfield(L, -2, "damage");
        lua_pushboolean(L, isLethal ? 1 : 0); lua_setfield(L, -2, "is_lethal");
        lua_pushinteger(L, activeTeam);    lua_setfield(L, -2, "active_team");
    });
}

void DispatchWormImpulse(float impulseX, float impulseY, float speed) {
    if (!g_L || g_loadedScripts == 0) return;
    FireEvent("worm_impulse", [&](lua_State* L) {
        lua_newtable(L);
        lua_pushnumber(L, impulseX); lua_setfield(L, -2, "impulse_x");
        lua_pushnumber(L, impulseY); lua_setfield(L, -2, "impulse_y");
        lua_pushnumber(L, speed);    lua_setfield(L, -2, "speed");
    });
}

bool AreCratesBlocked() { return g_cratesBlocked; }
bool IsCraftingBlocked() { return g_craftBlocked; }
int LoadedScriptCount() { return g_loadedScripts; }

} // namespace lua_runtime
} // namespace projectwmd
