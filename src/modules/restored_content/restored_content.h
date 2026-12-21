#pragma once

#include <cstdint>

namespace projectwmd {

class ModRegistry;

namespace restored_content {

using LogFn = void(*)(const char* fmt, ...);
using PatchCallSiteFn = bool(*)(uintptr_t addr, const uint8_t expected[5], void* targetFn);

void Init(const ModRegistry* registry, LogFn logFn);
bool InstallHooks(PatchCallSiteFn patchCallSite);
void SyncRuntimeFlags();

} // namespace restored_content
} // namespace projectwmd
