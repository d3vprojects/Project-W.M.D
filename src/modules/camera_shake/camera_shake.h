#pragma once

#include <cstdint>

namespace projectwmd {

class ModRegistry;

namespace camera_shake {

using LogFn = void(*)(const char* fmt, ...);
using PatchCallSiteFn = bool(*)(uintptr_t addr, const uint8_t expected[5], void* targetFn);
using PatchVtableEntryFn = bool(*)(uintptr_t vtableSlotAddr, uintptr_t expectedOrig, void* targetFn);

// Initialize the Camera Shake module with the active ModRegistry and logger.
void Init(const ModRegistry* registry, LogFn logFn);

// Install byte-verified native hooks for explosion capture and camera shake update.
// Returns true if both hooks were installed cleanly.
bool InstallHooks(PatchCallSiteFn patchCallSite, PatchVtableEntryFn patchVtableEntry = nullptr);

// Reset runtime trauma state (e.g. on mod disable or match reset).
void Reset();

// Shared Camera Mixer entry point for Lua/external mods (adds trauma cleanly).
void AddExternalTrauma(float amount);

// Returns current additive camera trauma [0.0 .. 1.35] for synchronized post-FX.
float GetCurrentTrauma();

} // namespace camera_shake
} // namespace projectwmd
