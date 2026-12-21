#pragma once

#include <cstdint>

namespace projectwmd {

class ModRegistry;
class ModeRegistry;

namespace wild_modes {

using LogFn = void(*)(const char* fmt, ...);
using ShowToastFn = void(*)(const char* text, bool immediate);
using PatchCallSiteFn = bool(*)(uintptr_t addr, const uint8_t expected[5], void* targetFn);
using PatchVtableEntryFn = bool(*)(uintptr_t slotAddr, uintptr_t expectedFn, void* newFn);

void Init(const ModRegistry* mods, ModeRegistry* modes, LogFn logFn, ShowToastFn toastFn = nullptr);
bool InstallHooks(PatchCallSiteFn patchCallSite, PatchVtableEntryFn patchVtableEntry = nullptr);

// Called each TurnLogic::Update tick to enforce active wild mode rules (Gun Game, Russian Roulette).
void OnTurnLogicTick(int mainState = -1);

// Returns true when an active wild mode (e.g. Gun Game) or Lua mode disables match crafting.
bool IsCraftingDisabledForMatch();

// Monarch mode passives: Command Aura (+15% bodyguard damage) & Heavyweight (-35% Monarch knockback).
int  ScaleMonarchDamage(int damage);
void ScaleMonarchImpulse(void* worm, float* ix, float* iy);

// Hot Potato mode: damage transfer, death-explosion supercharge, & overhead warning badge query.
void OnWormDamaged(void* victimWorm, int damage, bool wormDied);
void ModifyHotPotatoExplosion(void* explDesc);
bool GetHotPotatoOverheadAlert(uint32_t wormHandle, int* outDangerTier, int* outTurnsLeft);

} // namespace wild_modes
} // namespace projectwmd
