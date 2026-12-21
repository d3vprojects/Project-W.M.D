#pragma once

#include <cstdint>

namespace projectwmd {

class ModRegistry;

namespace weapon_fusion {

using LogFn              = void(*)(const char* fmt, ...);
using ToastFn            = void(*)(const char* text, bool immediate);
using PatchCallSiteFn    = bool(*)(uintptr_t addr, const uint8_t expected[5], void* targetFn);
using PatchVtableEntryFn = bool(*)(uintptr_t slotAddr, uintptr_t expectedFn, void* newFn);

void Init(const ModRegistry* mods, LogFn logFn, ToastFn toastFn = nullptr);
bool InstallHooks(PatchCallSiteFn patchCallSite, PatchVtableEntryFn patchVtableEntry);

// Forwarded from Hook_Tab_OnInput in dinput8_proxy.cpp when a cIP2_2DTabButton is clicked.
// Returns true if Weapon Fusion consumed the click.
bool OnTabButtonInput(void* tabBtn, uint8_t pressed);

// Forwarded from Hook_TurnLogic_Update in rapid_play.cpp to handle Auto-Skip Turn,
// multi-turn fusion progression, dead-worm checks, and 0-ammo slot pruning.
void OnTurnLogicTick(void* turnLogic, int32_t mainState);

// Forwarded from Hook_Worm_AddPendingDamage in hitstop.cpp to cancel Tier 2/3 fusions
// when the specific worm that started the fusion takes >= minCancelDamage HP.
void OnWormDamaged(void* worm, int damage, bool isLethal);

} // namespace weapon_fusion
} // namespace projectwmd
