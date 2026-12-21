#pragma once

#include <cstdint>

namespace projectwmd {

class ModRegistry;

namespace rapid_play {

using LogFn = void(*)(const char* fmt, ...);
using PatchCallSiteFn = bool(*)(uintptr_t addr, const uint8_t expected[5], void* targetFn);
using PatchVtableEntryFn = bool(*)(uintptr_t slotAddr, uintptr_t expectedFn, void* newFn);

void Init(const ModRegistry* registry, LogFn logFn);
bool InstallHooks(PatchCallSiteFn patchCallSite, PatchVtableEntryFn patchVtableEntry);

} // namespace rapid_play
} // namespace projectwmd
