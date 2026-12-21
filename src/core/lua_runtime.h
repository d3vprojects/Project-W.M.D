#pragma once

#include <cstdint>

namespace projectwmd {

class ModRegistry;
class ModeRegistry;

namespace lua_runtime {

using LogFn = void(*)(const char* fmt, ...);
using AddTraumaFn = void(*)(float amount);
using TriggerHitstopFn = void(*)(float freezeSec, float slowScale, float slowSec);
using ShowToastFn = void(*)(const char* text, bool immediate);

struct HostCallbacks {
    AddTraumaFn      addTrauma      = nullptr;
    TriggerHitstopFn triggerHitstop = nullptr;
    ShowToastFn      showToast      = nullptr;
};

// Initializes embedded Lua 5.4 VM and loads mods/<folder>/mod.lua for all discovered mods.
void Init(const ModRegistry* mods, ModeRegistry* modes, LogFn logFn, const HostCallbacks& cbs);

// Cleanly closes the Lua VM (safe on DLL_PROCESS_DETACH).
void Shutdown();

// Called each simulation tick from TurnLogic::Update (tracks match_start/end, worm_kill, turn_tick).
void OnTurnLogicTick();

// Event Bus dispatchers (called from centralized Core/module hooks):
void DispatchExplosion(float x, float y, float radius, float damage, float pushForce);
void DispatchWormDamage(int damage, bool isLethal);
void DispatchWormImpulse(float impulseX, float impulseY, float speed);

// Shared match rule arbitrators (queried by crate & crafting hooks; reset automatically on match end):
bool AreCratesBlocked();
bool IsCraftingBlocked();

// Returns number of loaded mod.lua scripts.
int LoadedScriptCount();

} // namespace lua_runtime
} // namespace projectwmd
