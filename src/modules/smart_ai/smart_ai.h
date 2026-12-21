#pragma once

#include <cstdint>

namespace projectwmd {

class ModRegistry;

namespace smart_ai {

using LogFn           = void(*)(const char* fmt, ...);
using PatchCallSiteFn = bool(*)(uintptr_t addr, const uint8_t expected[5], void* targetFn);

void Init(const ModRegistry* mods, LogFn logFn);
bool InstallHooks(PatchCallSiteFn patchCallSite);

// Called each TurnLogic::Update tick to update the Adaptive Opponent & Battlefield Analyzer
// and keep AI difficulty profiles synced live with MODS settings.
void OnTurnLogicTick();

} // namespace smart_ai
} // namespace projectwmd
