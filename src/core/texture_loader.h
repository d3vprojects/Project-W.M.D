#pragma once

#include <cstdint>
#include <string>

namespace projectwmd {

// Loads arbitrary PNG/JPG/BMP files from disk into Worms W.M.D's native cRM_Texture
// resource manager (via Ghidra-verified FUN_0044d2a0 + FUN_00450c00) and caches m_ResIDs.
// Optionally returns natural pixel dimensions via outW/outH for aspect-ratio fitting.
// Always call from the UI/main thread (never from DllMain).
uint32_t LoadImageFileAsResId(const std::string& filePath, int* outW = nullptr, int* outH = nullptr);
// Same as LoadImageFileAsResId, but returns the underlying cRM_Texture* pointer directly (for XDraw2D/OpenGL).
void* LoadImageFileAsCrmTexture(const std::string& filePath, int* outW = nullptr, int* outH = nullptr);

// Built-in procedural fallback icons & UI textures (always available, zero external file required)
uint32_t GetCoreIconResId();
uint32_t GetDefaultModIconResId();
uint32_t GetModRowIconResId(const std::string& modId, const std::string& iconPath, bool isCore, bool enabled);
uint32_t GetSettingBoxTexResId();
uint32_t GetScrollTrackTexResId();
uint32_t GetScrollThumbTexResId();

// Engine's built-in transparent/blank texture m_ResID (verified from FUN_004c2a50)
uint32_t GetBlankTexResId();

// Clean shutdown of Gdiplus token (safe to call on DLL_PROCESS_DETACH if initialized)
void ShutdownTextureLoader();

} // namespace projectwmd
