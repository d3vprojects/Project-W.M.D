#pragma once

#include <cstdint>

namespace projectwmd {

class ModRegistry;

namespace hitstop {

using LogFn = void(*)(const char* fmt, ...);
using PatchCallSiteFn = bool(*)(uintptr_t addr, const uint8_t expected[5], void* targetFn);
using PatchVtableEntryFn = bool(*)(uintptr_t slotAddr, uintptr_t expectedFn, void* newFn);

// Initialize the Hitstop module with the active ModRegistry and logger.
void Init(const ModRegistry* registry, LogFn logFn);

// Install byte-verified native hooks for simulation task tree, particle step,
// Worm damage, and Worm launch impulse.
bool InstallHooks(PatchCallSiteFn patchCallSite, PatchVtableEntryFn patchVtableEntry);

// Reset runtime hitstop/slow-mo state.
void Reset();

// Shared Time Controller entry point for Lua/external mods.
void TriggerExternalHitstop(float freezeSec, float slowScale, float slowSec);

// Returns current impact intensity [0.0 .. 1.0] during hitstop freeze/slow-mo for synced post-FX.
float GetCurrentIntensity();

} // namespace hitstop
} // namespace projectwmd
