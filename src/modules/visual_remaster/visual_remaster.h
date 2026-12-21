#pragma once

#include <cstdint>

namespace projectwmd {

class ModRegistry;

namespace visual_remaster {

using LogFn = void(*)(const char* fmt, ...);

// Initialize the Visual Remaster module with the active ModRegistry and logger.
void Init(const ModRegistry* registry, LogFn logFn);

// Install OpenGL SwapBuffers IAT hooks (Worms W.M.D.exe, qwindows.dll, glut32.dll)
// and start a short deferred watcher in case qwindows.dll loads after DeferredSteamInitThread.
bool InstallHooks();

// Called on every in-game explosion (from the shared ExplosionDesc hook) with world coordinates
// and blast parameters so screen-space shockwaves, heat-haze, and dynamic radial lighting align
// pixel-accurately with the explosion.
void NotifyExplosion(float worldX, float worldY, float radius, float damage, float pushForce);

// Spawn subtle sizzling fuse sparks + smoke wisp (e.g. Hot Potato last-turn burning fuse).
void SpawnFuseSparks(float worldX, float worldY);

// Reset transient runtime effects (active shockwaves/lights) e.g. on cleanup.
void Reset();

} // namespace visual_remaster
} // namespace projectwmd
