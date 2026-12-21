#pragma once

#include <cstdint>

namespace projectwmd {

class ModRegistry;

namespace core_qol {

using LogFn = void(*)(const char* fmt, ...);
using ToastFn = void(*)(const char* text, bool priority);
using PatchCallSiteFn = bool(*)(uintptr_t addr, const uint8_t expected[5], void* targetFn);
using PatchVtableEntryFn = bool(*)(uintptr_t slotAddr, uintptr_t expectedFn, void* newFn);
using PatchBytesFn = bool(*)(uintptr_t addr, const uint8_t* expected, const uint8_t* replacement, size_t len);

void Init(const ModRegistry* registry, LogFn logFn, ToastFn toastFn = nullptr);

// Install Core hooks & byte patches (Worm::Rebound, TaskMan::TickSimulation, Local Lobby freedom, Solo Sandbox).
bool InstallHooks(PatchCallSiteFn patchCallSite, PatchVtableEntryFn patchVtableEntry, PatchBytesFn patchBytes);

// Called every TurnLogic::Update tick to apply Solo Sandbox (infinite timer, infinite ammo/ingredients, toast).
void OnTurnLogicTick(void* turnLogic);
void OnRightMouseUp();

// Returns true when Sandbox mode is active in the current match.
bool IsSoloSandboxActive();
// Returns true when the current match is online (gameplay mods must stay 100% vanilla).
bool IsOnlineSafeMode();
void SetLobbySlot0IsCpu(bool isCpu);
void SetSandboxModeSelected(bool selected);

// Returns true if ProjectWMD Core's "Unlock All Rewards" setting is ON.
bool IsUnlockAllRewardsEnabled();

// Applies or restores RewardsMan unlock flags across all 12 reward categories.
// Safe to call repeatedly (only runs when RewardsMan is ready and state/revision changed).
void SyncUnlockAllRewards();

// Returns 1 (normal) or 2..4 while Fast-Forward hotkey (F or Right Shift) is held in a match.
int GetFastForwardMultiplier();

// Scales incoming worm damage according to Core's Damage Scale setting (50%..300%).
int ScaleIncomingDamage(int damage);

// Syncs PhysicsMan WorldGravity (+0x9714) and WorldMaxWind (+0x971C) to the active Scheme's Extended settings.
void SyncExtendedSchemePhysics();

// --- Extended Scheme (Native Scheme Editor -> Game tab + per-scheme persistence) ---
// fieldIdx: 0=Bouncing Worms, 1=Custom Gravity, 2=Wind Multiplier, 3=Damage Scale
int         GetExtendedSchemeOptionCount(int fieldIdx);
const char* GetExtendedSchemeOptionLabel(int fieldIdx, int optIdx);
int         GetExtendedSchemeField(int fieldIdx);
void        SetExtendedSchemeField(int fieldIdx, int optIdx);
void        SyncActiveSchemeFromEngine();
void        OnSchemeSelected(const char* rawSchemeName);
void        OnSaveSchemeClicked();

} // namespace core_qol
} // namespace projectwmd
